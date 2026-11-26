#include "mod_packages.h"
#include "psx_sha256.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include <cstdlib>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;
using namespace PSXRecompV4;

static int failures;
static int session_resets;

static void check(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << "\n";
        failures++;
    }
}

static void write_text(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << text;
}

static void write_bytes(const fs::path& path, const std::vector<uint8_t>& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write((const char*)bytes.data(), (std::streamsize)bytes.size());
}

static std::string sha256_hex(const std::vector<uint8_t>& bytes) {
    uint8_t digest[32];
    psx_sha256_compute(bytes.data(), bytes.size(), digest);
    static const char hex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < 32; ++i) {
        out[i * 2] = hex[digest[i] >> 4];
        out[i * 2 + 1] = hex[digest[i] & 15];
    }
    return out;
}

static void write_deflated_package(const fs::path& path) {
    static const char* compressed_hex =
        "4bcb2fca4d2c892f4b2d2acecccf53b05530e4ca4c01524a5599057ab9f929"
        "4a5c082925433d033d0325aebcc4dc541037ca3340c117a4a428b5383f07a80"
        "e2498929a9c93589458925996aac4151d5d9258949e5a121bcb950ed4140f313"
        "ad827345837c4353844890b00";
    std::vector<uint8_t> compressed;
    for (const char* p = compressed_hex; *p; p += 2)
        compressed.push_back((uint8_t)std::stoul(std::string(p, 2), nullptr, 16));
    std::vector<uint8_t> zip;
    auto le16 = [&](uint16_t v) {
        zip.push_back((uint8_t)v); zip.push_back((uint8_t)(v >> 8));
    };
    auto le32 = [&](uint32_t v) {
        le16((uint16_t)v); le16((uint16_t)(v >> 16));
    };
    const std::string name = "manifest.toml";
    le32(0x04034b50); le16(20); le16(0); le16(8); le16(0); le16(0);
    le32(0x7d8454e1); le32((uint32_t)compressed.size()); le32(127);
    le16((uint16_t)name.size()); le16(0);
    zip.insert(zip.end(), name.begin(), name.end());
    zip.insert(zip.end(), compressed.begin(), compressed.end());
    const uint32_t central_offset = (uint32_t)zip.size();
    le32(0x02014b50); le16(20); le16(20); le16(0); le16(8); le16(0); le16(0);
    le32(0x7d8454e1); le32((uint32_t)compressed.size()); le32(127);
    le16((uint16_t)name.size()); le16(0); le16(0); le16(0); le16(0);
    le32(0); le32(0);
    zip.insert(zip.end(), name.begin(), name.end());
    const uint32_t central_size = (uint32_t)zip.size() - central_offset;
    le32(0x06054b50); le16(0); le16(0); le16(1); le16(1);
    le32(central_size); le32(central_offset); le16(0);
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write((const char*)zip.data(), (std::streamsize)zip.size());
}

static std::string manifest(const std::string& id, const std::string& version,
                            const std::string& extra = {}) {
    return
        "format_version = 1\n"
        "id = \"" + id + "\"\n"
        "version = \"" + version + "\"\n"
        "name = \"" + id + "\"\n"
        "author = \"Test Author\"\n"
        "source_name = \"Upstream project\"\n"
        "source_url = \"https://example.com/project\"\n"
        "resolver = \"declarative\"\n"
        "[[author_link]]\n"
        "name = \"Test Author\"\n"
        "url = \"https://example.com/author\"\n"
        "[[target]]\n"
        "game_id = \"SLUS-TEST\"\n" + extra;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "psxrecomp-mod-package-test";
    std::error_code ec;
    fs::remove_all(root, ec);

    {
        const uint8_t abc[] = {'a', 'b', 'c'};
        uint8_t one_shot[32], streamed[32];
        psx_sha256_compute(abc, sizeof(abc), one_shot);
        psx_sha256_ctx hash;
        psx_sha256_init(&hash);
        psx_sha256_update(&hash, abc, 1);
        psx_sha256_update(&hash, abc + 1, 2);
        psx_sha256_final(&hash, streamed);
        check(std::equal(one_shot, one_shot + 32, streamed),
              "streaming SHA-256 must match one-shot hashing");
    }

    write_text(root / "packages/base.mod/1.0.0/manifest.toml",
               manifest("base.mod", "1.0.0",
                   "\n[[option]]\n"
                   "id = \"difficulty\"\n"
                   "label = \"Difficulty\"\n"
                   "type = \"choice\"\n"
                   "default = \"normal\"\n"
                   "[[option.choice]]\nvalue = \"normal\"\nlabel = \"Normal\"\n"
                   "[[option.choice]]\nvalue = \"hard\"\nlabel = \"Hard\"\n"
                   "[[patch]]\n"
                   "target = \"main_exe\"\n"
                   "address = 2147487744\n"
                   "expected = \"01 02 03 04\"\n"
                   "replace = \"05 06 07 08\"\n"
                   "when_option = \"difficulty\"\n"
                   "when_value = \"hard\"\n"
                   "[[derived_disc]]\n"
                   "kind = \"vcdiff\"\n"
                   "patch = \"assets/base.xdelta3\"\n"
                   "patch_sha256 = \"0000000000000000000000000000000000000000000000000000000000000000\"\n"
                   "output_size = 123456\n"
                   "output_sha256 = \"1111111111111111111111111111111111111111111111111111111111111111\"\n"
                   "when_option = \"difficulty\"\n"
                   "when_value = \"hard\"\n"));
    write_text(root / "packages/base.mod/1.0.0/assets/base.xdelta3", "test");
    write_text(root / "packages/addon.mod/2.0.0/manifest.toml",
               manifest("addon.mod", "2.0.0",
                   "\n[[dependency]]\nid = \"base.mod\"\nversion = \"^1.0.0\"\n"));

    ModPackageManager manager(root);
    std::string error;
    check(manager.scan(&error), error.c_str());
    const ModPackage& metadata_package =
        manager.packages().at("base.mod").at("1.0.0");
    check(metadata_package.source_url == "https://example.com/project",
          "package source URL must be retained");
    check(metadata_package.author_links.size() == 1 &&
              metadata_package.author_links[0].name == "Test Author" &&
              metadata_package.author_links[0].url == "https://example.com/author",
          "package author links must be retained");
    write_deflated_package(root / "zip.psxmod");
    check(manager.install_archive(root / "zip.psxmod", nullptr, nullptr, &error),
          error.c_str());
    check(manager.packages().count("zip.mod") == 1,
          "deflated .psxmod must install");
    if (const char* external = std::getenv("PSXMOD_TEST_ARCHIVE");
        external && external[0]) {
        std::string installed_id, installed_version;
        check(manager.install_archive(external, &installed_id, &installed_version,
                                      &error),
              error.c_str());
        check(!installed_id.empty() && !installed_version.empty(),
              "external package must report installed identity");
    }
    check(manager.load_state(&error), error.c_str());
    check(manager.set_enabled("addon.mod", true, &error), error.c_str());
    ModResolution missing = manager.resolve("SLUS-TEST");
    check(!missing.ok, "missing dependency must fail resolution");
    check(manager.set_enabled("base.mod", true, &error), error.c_str());
    check(manager.set_option("base.mod", "difficulty", "hard", &error), error.c_str());
    check(!manager.set_option("base.mod", "difficulty", "impossible", &error),
          "invalid choice must be rejected");

    ModResolution resolved = manager.resolve("SLUS-TEST");
    check(resolved.ok, "valid dependency graph must resolve");
    check(resolved.ordered.size() == 2, "two packages should resolve");
    check(resolved.ordered.size() == 2 && resolved.ordered[0]->id == "base.mod",
          "dependency must precede dependent");
    check(resolved.writes.size() == 1, "selected declarative patch must resolve");
    check(resolved.writes.size() == 1 &&
              resolved.writes[0].location == 0x80001000ull &&
              resolved.writes[0].replacement[0] == 5,
          "resolved write must retain guest address and bytes");
    check(resolved.derived_discs.size() == 1 &&
              resolved.derived_discs[0].output_size == 123456,
          "selected derived-disc recipe must resolve");
    check(resolved.fingerprint.size() == 64, "plan fingerprint must be SHA-256 hex");
    const std::string fingerprint = resolved.fingerprint;

    check(manager.save_state(&error), error.c_str());
    ModPackageManager reload(root);
    check(reload.scan(&error), error.c_str());
    check(reload.load_state(&error), error.c_str());
    check(reload.resolve("SLUS-TEST").fingerprint == fingerprint,
          "saved state must resolve deterministically");
    check(!reload.remove_version("base.mod", "1.0.0", &error),
          "active package cannot be removed");
    check(reload.set_enabled("base.mod", false, &error), error.c_str());
    check(!reload.remove_version("base.mod", "1.0.0", &error),
          "enabled dependent must protect required version");
    check(reload.set_enabled("addon.mod", false, &error), error.c_str());
    check(reload.remove_version("base.mod", "1.0.0", &error), error.c_str());

    write_text(root / "packages/conflict.a/1.0.0/manifest.toml",
               "format_version = 1\n"
               "id = \"conflict.a\"\n"
               "version = \"1.0.0\"\n"
               "name = \"conflict.a\"\n"
               "resolver = \"declarative\"\n"
               "conflicts = [\"conflict.b\"]\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n");
    write_text(root / "packages/conflict.b/1.0.0/manifest.toml",
               manifest("conflict.b", "1.0.0"));
    check(reload.scan(&error), error.c_str());
    check(reload.set_enabled("conflict.a", true, &error), error.c_str());
    check(reload.set_enabled("conflict.b", true, &error), error.c_str());
    check(reload.selections().at("conflict.a").enabled &&
              reload.selections().at("conflict.b").enabled,
          "enabling a package must not silently disable another package");
    check(!reload.resolve("SLUS-TEST").ok,
          "declared conflicts must fail resolution");

    write_text(root / "packages/matrix.mod/1.0.0/manifest.toml",
               manifest("matrix.mod", "1.0.0",
                   "\n[[option]]\n"
                   "id = \"title\"\n"
                   "label = \"Title\"\n"
                   "type = \"choice\"\n"
                   "default = \"mega\"\n"
                   "[[option.choice]]\n"
                   "value = \"mega\"\n"
                   "label = \"Mega\"\n"
                   "[[option.choice]]\n"
                   "value = \"rockman\"\n"
                   "label = \"Rockman\"\n"
                   "\n[[option]]\n"
                   "id = \"script\"\n"
                   "label = \"Script\"\n"
                   "type = \"choice\"\n"
                   "default = \"original\"\n"
                   "[[option.choice]]\n"
                   "value = \"original\"\n"
                   "label = \"Original\"\n"
                   "[[option.choice]]\n"
                   "value = \"retranslation\"\n"
                   "label = \"Retranslation\"\n"
                   "\n[[derived_disc]]\n"
                   "kind = \"vcdiff\"\n"
                   "patch = \"assets/matrix.xdelta3\"\n"
                   "patch_sha256 = \"2222222222222222222222222222222222222222222222222222222222222222\"\n"
                   "output_size = 222222\n"
                   "output_sha256 = \"3333333333333333333333333333333333333333333333333333333333333333\"\n"
                   "when = { title = \"rockman\", script = \"retranslation\" }\n"));
    write_text(root / "packages/matrix.mod/1.0.0/assets/matrix.xdelta3", "test");
    check(reload.scan(&error), error.c_str());
    check(reload.set_enabled("conflict.a", false, &error), error.c_str());
    check(reload.set_enabled("conflict.b", false, &error), error.c_str());
    check(reload.set_enabled("matrix.mod", true, &error), error.c_str());
    check(reload.set_option("matrix.mod", "title", "rockman", &error), error.c_str());
    check(reload.set_option("matrix.mod", "script", "retranslation", &error), error.c_str());
    ModResolution matrix = reload.resolve("SLUS-TEST");
    check(matrix.ok && matrix.derived_discs.size() == 1 &&
              matrix.derived_discs[0].output_size == 222222,
          "multi-option derived-disc condition must match selected values");

    mod_clear_builtin_resolvers_for_tests();
    bool resolver_context_seen = false;
    check(mod_register_builtin_resolver(
              "context-test",
              [&](const ModPackage& package, const ModSelection& selection,
                  const ModBuiltinResolverContext& context,
                  std::vector<ModResolution::Write>& writes,
                  std::vector<std::string>& errors) {
                  (void)writes;
                  (void)errors;
                  resolver_context_seen =
                      package.id == "context.consumer" &&
                      selection.enabled &&
                      context.active_packages &&
                      context.selections &&
                      context.active_packages->count("context.provider") == 1 &&
                      context.active_packages->count("context.consumer") == 1 &&
                      context.selections->at("context.provider").enabled &&
                      context.selections->at("context.consumer").enabled;
                  return resolver_context_seen;
              }),
          "test resolver must register");
    write_text(root / "packages/context.provider/1.0.0/manifest.toml",
               manifest("context.provider", "1.0.0"));
    write_text(root / "packages/context.consumer/1.0.0/manifest.toml",
               "format_version = 1\n"
               "id = \"context.consumer\"\n"
               "version = \"1.0.0\"\n"
               "name = \"context.consumer\"\n"
               "resolver = \"builtin:context-test\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n");
    check(reload.scan(&error), error.c_str());
    check(reload.set_enabled("matrix.mod", false, &error), error.c_str());
    check(reload.set_enabled("context.provider", true, &error), error.c_str());
    check(reload.set_enabled("context.consumer", true, &error), error.c_str());
    ModResolution context_resolution = reload.resolve("SLUS-TEST");
    check(context_resolution.ok && resolver_context_seen,
          "built-in resolver must receive active package selection context");
    check(reload.set_enabled("context.consumer", false, &error), error.c_str());
    check(reload.set_enabled("context.provider", false, &error), error.c_str());
    mod_clear_builtin_resolvers_for_tests();

    mod_clear_plugins_for_tests();
    check(mod_register_vblank_plugin(
              "test.vblank", +[]() {}),
          "test plugin must register");
    check(mod_register_session_reset_plugin(
              "test.vblank", +[]() { ++session_resets; }),
          "session cleanup must register independently of active features");
    check(!mod_register_session_reset_plugin("test.vblank", +[]() {}),
          "duplicate session cleanup must be rejected");
    // No manifest or active plan exists yet: deselected plugins still clean
    // up the host state left by the previous session.
    mod_reset_plugin_sessions();
    mod_reset_plugin_sessions();
    check(session_resets == 2, "each session boundary must invoke registered cleanup");
    write_text(root / "packages/plugin.mod/1.0.0/manifest.toml",
               "format_version = 5\n"
               "id = \"plugin.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Plugin Mod\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"vblank\"\n"
               "name = \"VBlank Plugin\"\n"
               "[[plugin]]\n"
               "feature = \"vblank\"\n"
               "id = \"test.vblank\"\n");
    check(reload.scan(&error), error.c_str());
    check(reload.set_feature_enabled(
              "plugin.mod", "vblank", true, &error), error.c_str());
    ModResolution plugin_resolution = reload.resolve("SLUS-TEST");
    check(plugin_resolution.ok && plugin_resolution.plugins.size() == 1 &&
              plugin_resolution.plugins[0].id == "test.vblank" &&
              plugin_resolution.plugins[0].package_id == "plugin.mod" &&
              plugin_resolution.plugins[0].feature_id == "vblank",
          "enabled trusted plugin must resolve with feature ownership");
    const std::string plugin_fingerprint = plugin_resolution.fingerprint;
    check(reload.set_feature_enabled(
              "plugin.mod", "vblank", false, &error), error.c_str());
    ModResolution plugin_disabled = reload.resolve("SLUS-TEST");
    check(plugin_disabled.ok && plugin_disabled.plugins.empty() &&
              plugin_disabled.fingerprint != plugin_fingerprint,
          "disabling a plugin feature must remove its activation and change "
          "the fingerprint");
    check(reload.set_feature_enabled(
              "plugin.mod", "vblank", true, &error), error.c_str());
    mod_clear_plugins_for_tests();
    ModResolution plugin_unavailable = reload.resolve("SLUS-TEST");
    check(!plugin_unavailable.ok &&
              std::any_of(
                  plugin_unavailable.errors.begin(),
                  plugin_unavailable.errors.end(),
                  [](const std::string& item) {
                      return item.find(
                          "trusted plugin is unavailable: test.vblank") !=
                          std::string::npos;
                  }),
          "enabled plugin must fail closed when its trusted implementation "
          "is unavailable");
    check(reload.set_feature_enabled(
              "plugin.mod", "vblank", false, &error), error.c_str());

    /* A function-entry hook is selected by id exactly like activation and
     * VBlank plugins; a manifest naming only such an implementation must
     * resolve, and must still fail closed once it is gone. */
    const PSXModFunctionEntryCallback entry_hook = +[](CPUState*, uint32_t) {};
    check(mod_register_function_entry_plugin("test.entry", 0x80010000u, entry_hook),
          "function-entry plugin must register");
    check(!mod_register_function_entry_plugin(
              "test.entry", 0x80010000u, +[](CPUState*, uint32_t) {}),
          "duplicate function-entry hook must be rejected");
    check(!mod_register_function_entry_plugin(
              "test.entry", 0x00010000u, +[](CPUState*, uint32_t) {}),
          "a KUSEG alias of a hooked function is the same hook");
    write_text(root / "packages/entry.mod/1.0.0/manifest.toml",
               "format_version = 5\n"
               "id = \"entry.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Entry Mod\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"entry\"\n"
               "name = \"Entry Plugin\"\n"
               "[[plugin]]\n"
               "feature = \"entry\"\n"
               "id = \"test.entry\"\n");
    check(reload.scan(&error), error.c_str());
    check(reload.set_feature_enabled("entry.mod", "entry", true, &error),
          error.c_str());
    ModResolution entry_resolution = reload.resolve("SLUS-TEST");
    check(entry_resolution.ok && entry_resolution.plugins.size() == 1 &&
              entry_resolution.plugins[0].id == "test.entry",
          "enabled function-entry plugin must resolve");
    const std::vector<ModFunctionEntryHook> entry_hooks =
        mod_function_entry_hooks("test.entry");
    check(entry_hooks.size() == 1 && entry_hooks[0].address == 0x80010000u &&
              entry_hooks[0].callback == entry_hook,
          "an implementation exposes exactly the hooks it registered");
    check(mod_function_entry_hooks("test.missing").empty(),
          "an unregistered implementation exposes no hooks");
    /* Audit: a hook registered under a sub-id of the package's declared
     * plugin can never be activated by a plan and must be reported. */
    check(mod_register_function_entry_plugin("test.entry.hud", 0x80020000u, entry_hook),
          "sub-id function-entry plugin must register");
    {
        const fs::path audit_root = root / "audit-authored";
        write_text(audit_root / "entry.mod/1.0.0/manifest.toml",
                   "format_version = 5\n"
                   "id = \"entry.mod\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Entry Mod\"\n"
                   "resolver = \"declarative\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n"
                   "[[feature]]\n"
                   "id = \"entry\"\n"
                   "name = \"Entry Plugin\"\n"
                   "[[plugin]]\n"
                   "feature = \"entry\"\n"
                   "id = \"test.entry\"\n");
        const ModPluginAudit audit = mod_audit_registered_plugins({audit_root});
        check(audit.errors.empty() && audit.manifests == 1,
              "audit must read every authored manifest");
        check(std::find(audit.declared.begin(), audit.declared.end(),
                        "test.entry") != audit.declared.end(),
              "audit must collect declared [[plugin]] ids");
        check(audit.undeclared.size() == 1 && audit.undeclared[0] == "test.entry.hud",
              "audit must report exactly the registered-but-undeclared id");
        const ModPluginAudit missing = mod_audit_registered_plugins({root / "absent"});
        check(!missing.errors.empty(), "audit must report an unreadable root");
    }
    mod_clear_plugins_for_tests();
    ModResolution entry_unavailable = reload.resolve("SLUS-TEST");
    check(!entry_unavailable.ok,
          "enabled function-entry plugin must fail closed when unregistered");
    check(reload.set_feature_enabled("entry.mod", "entry", false, &error),
          error.c_str());
    write_text(root / "packages/features.mod/1.0.0/manifest.toml",
               manifest("features.mod", "1.0.0",
                   "\n[[feature]]\n"
                   "id = \"title-screen\"\n"
                   "name = \"Title Screen\"\n"
                   "group = \"Localization\"\n"
                   "\n[[feature]]\n"
                   "id = \"retranslation\"\n"
                   "name = \"Retranslation\"\n"
                   "group = \"Localization\"\n"
                   "quick = true\n"
                   "\n[[feature]]\n"
                   "id = \"title-collision\"\n"
                   "name = \"Title Collision\"\n"
                   "\n[[feature]]\n"
                   "id = \"title-identical\"\n"
                   "name = \"Title Identical\"\n"
                   "\n[[feature]]\n"
                   "id = \"title-partial-compatible\"\n"
                   "name = \"Title Partial Compatible\"\n"
                   "\n[[feature]]\n"
                   "id = \"title-partial-conflict\"\n"
                   "name = \"Title Partial Conflict\"\n"
                   "\n[[option]]\n"
                   "feature = \"title-screen\"\n"
                   "id = \"variant\"\n"
                   "label = \"Variant\"\n"
                   "type = \"choice\"\n"
                   "default = \"usa\"\n"
                   "[[option.choice]]\n"
                   "value = \"usa\"\n"
                   "label = \"Mega Man X6\"\n"
                   "[[option.choice]]\n"
                   "value = \"japan\"\n"
                   "label = \"Rockman X6\"\n"
                   "\n[[option]]\n"
                   "feature = \"retranslation\"\n"
                   "id = \"variant\"\n"
                   "label = \"Variant\"\n"
                   "type = \"boolean\"\n"
                   "default = \"true\"\n"
                   "\n[[patch]]\n"
                   "feature = \"title-screen\"\n"
                   "target = \"main_exe\"\n"
                   "address = 2147495936\n"
                   "expected = \"0102\"\n"
                   "replace = \"a1a2\"\n"
                   "when = { variant = \"japan\" }\n"
                   "\n[[patch]]\n"
                   "feature = \"retranslation\"\n"
                   "target = \"disc_raw\"\n"
                   "offset = 23520\n"
                   "expected = \"03\"\n"
                   "replace = \"b3\"\n"
                   "when = { variant = \"true\" }\n"
                   "\n[[patch]]\n"
                   "feature = \"title-collision\"\n"
                   "target = \"main_exe\"\n"
                   "address = 2147495937\n"
                   "expected = \"02\"\n"
                   "replace = \"ff\"\n"
                   "\n[[patch]]\n"
                   "feature = \"title-identical\"\n"
                   "target = \"main_exe\"\n"
                   "address = 2147495936\n"
                   "expected = \"0102\"\n"
                   "replace = \"a1a2\"\n"
                   "\n[[patch]]\n"
                   "feature = \"title-partial-compatible\"\n"
                   "target = \"main_exe\"\n"
                   "address = 2147495937\n"
                   "expected = \"0209\"\n"
                   "replace = \"a2c9\"\n"
                   "\n[[patch]]\n"
                   "feature = \"title-partial-conflict\"\n"
                   "target = \"main_exe\"\n"
                   "address = 2147495937\n"
                   "expected = \"ff09\"\n"
                   "replace = \"a2c9\"\n"));
    check(reload.scan(&error), error.c_str());
    check(!reload.set_enabled("features.mod", true, &error),
          "feature-style package must not expose package enablement");
    check(reload.set_feature_option(
              "features.mod", "title-screen", "variant", "japan", &error),
          error.c_str());
    check(reload.set_feature_enabled(
              "features.mod", "title-screen", true, &error), error.c_str());
    check(reload.set_feature_enabled(
              "features.mod", "retranslation", true, &error), error.c_str());
    ModResolution features = reload.resolve("SLUS-TEST");
    check(features.ok && features.writes.size() == 2,
          "independently enabled features must compose their operations");
    check(features.ok && features.writes[0].feature_id == "title-screen" &&
              features.writes[1].feature_id == "retranslation",
          "resolved writes must retain feature ownership");
    check(reload.set_feature_enabled(
              "features.mod", "title-collision", true, &error), error.c_str());
    ModResolution collision = reload.resolve("SLUS-TEST");
    check(!collision.ok && collision.diagnostics.size() == 1,
          "overlapping feature writes must produce a structured diagnostic");
    check(!collision.diagnostics.empty() &&
              collision.diagnostics[0].feature_id == "title-collision" &&
              collision.diagnostics[0].other_feature_id == "title-screen" &&
              !collision.diagnostics[0].resource.empty(),
          "collision diagnostic must identify both features and the resource");
    check(reload.set_feature_enabled(
              "features.mod", "title-collision", false, &error), error.c_str());
    check(reload.set_feature_enabled(
              "features.mod", "title-identical", true, &error), error.c_str());
    ModResolution identical = reload.resolve("SLUS-TEST");
    check(identical.ok && identical.writes.size() == 2,
          "truly identical writes must coalesce deterministically");
    check(reload.set_feature_enabled(
              "features.mod", "title-partial-compatible", true, &error),
          error.c_str());
    ModResolution partial_compatible = reload.resolve("SLUS-TEST");
    check(partial_compatible.ok && partial_compatible.writes.size() == 3,
          "partially overlapping writes with matching expected and replacement "
          "bytes must compose");
    check(reload.set_feature_enabled(
              "features.mod", "title-partial-conflict", true, &error),
          error.c_str());
    ModResolution partial_conflict = reload.resolve("SLUS-TEST");
    check(!partial_conflict.ok && !partial_conflict.diagnostics.empty() &&
              partial_conflict.diagnostics[0].resource ==
                  "main_exe:0x80003001-0x80003002",
          "one differing expected byte in a partial overlap must identify "
          "the exact contested byte");
    check(reload.set_feature_enabled(
              "features.mod", "title-partial-conflict", false, &error),
          error.c_str());
    check(reload.save_state(&error), error.c_str());
    ModPackageManager feature_reload(root);
    check(feature_reload.scan(&error), error.c_str());
    check(feature_reload.load_state(&error), error.c_str());
    check(feature_reload.feature_enabled("features.mod", "title-screen") &&
              feature_reload.feature_enabled("features.mod", "retranslation") &&
              !feature_reload.feature_enabled("features.mod", "title-collision"),
          "per-feature enabled state must survive save/reload");
    check(feature_reload.feature_option_value(
              "features.mod", "title-screen", "variant") == "japan",
          "feature-scoped option values must survive save/reload");
    check(feature_reload.resolve("SLUS-TEST").fingerprint ==
              partial_compatible.fingerprint,
          "feature state must resolve deterministically after reload");
    {
        /* Quick Mods membership: manifest default, then the player's saved
         * choice; never activation or the execution fingerprint. */
        const auto fingerprint = feature_reload.resolve("SLUS-TEST").fingerprint;
        check(!feature_reload.quick_visible("features.mod", "title-screen") &&
                  feature_reload.quick_visible("features.mod", "retranslation"),
              "unsaved quick membership must follow the manifest quick flag");
        check(feature_reload.set_quick_visible("features.mod", "title-screen", true, &error),
              error.c_str());
        check(feature_reload.set_quick_visible("features.mod", "retranslation", false, &error),
              error.c_str());
        check(!feature_reload.set_quick_visible("unknown.mod", "unknown", true, &error),
              "quick membership of an unknown feature must be rejected");
        ModPackageManager quick_reload(root);
        check(quick_reload.scan(&error) && quick_reload.load_state(&error), error.c_str());
        check(quick_reload.quick_visible("features.mod", "title-screen") &&
                  !quick_reload.quick_visible("features.mod", "retranslation"),
              "saved quick membership must survive reload and override the manifest");
        check(quick_reload.feature_enabled("features.mod", "title-screen") &&
                  quick_reload.feature_enabled("features.mod", "retranslation") &&
                  quick_reload.resolve("SLUS-TEST").fingerprint == fingerprint,
              "quick membership must not change activation or the fingerprint");
        check(quick_reload.set_feature_enabled("features.mod", "title-screen", false, &error) &&
                  quick_reload.save_state(&error),
              error.c_str());
        ModPackageManager after_toggle(root);
        check(after_toggle.scan(&error) && after_toggle.load_state(&error), error.c_str());
        check(after_toggle.quick_visible("features.mod", "title-screen") &&
                  !after_toggle.feature_enabled("features.mod", "title-screen"),
              "activation edits must preserve quick membership");
        check(after_toggle.set_feature_enabled("features.mod", "title-screen", true, &error) &&
                  after_toggle.save_state(&error),
              error.c_str());
    }

    fs::create_directories(root / "selected", ec);
    write_text(root / "selected/bezel.png", "not a decoded image");
    write_text(root / "packages/resource.mod/1.0.0/manifest.toml",
               "format_version = 5\n"
               "id = \"resource.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Resource Mod\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"bezel\"\n"
               "name = \"Bezel\"\n"
               "[[resource]]\n"
               "feature = \"bezel\"\n"
               "id = \"artwork\"\n"
               "label = \"Artwork\"\n"
               "description = \"Pick image\"\n"
               "file_patterns = \"*.png,*.jpg\"\n"
               "file_description = \"Image files\"\n"
               "required = false\n");
    write_text(root / "packages/required-resource.mod/1.0.0/manifest.toml",
               "format_version = 5\n"
               "id = \"required-resource.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Required Resource Mod\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"bezel\"\n"
               "name = \"Bezel\"\n"
               "[[resource]]\n"
               "feature = \"bezel\"\n"
               "id = \"artwork\"\n"
               "label = \"Artwork\"\n"
               "required = true\n");
    check(feature_reload.scan(&error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "resource.mod", "bezel", true, &error), error.c_str());
    ModResolution resource_unset = feature_reload.resolve("SLUS-TEST");
    check(resource_unset.ok && resource_unset.resources.empty(),
          "optional resources must be omitted when no path is selected");
    check(feature_reload.set_feature_resource_path(
              "resource.mod", "bezel", "artwork",
              root / "selected/bezel.png", &error), error.c_str());
    ModResolution resource_selected = feature_reload.resolve("SLUS-TEST");
    check(resource_selected.ok && resource_selected.resources.size() == 1 &&
              resource_selected.resources[0].id == "artwork" &&
              resource_selected.resources[0].path ==
                  root / "selected/bezel.png",
          "selected feature resource path must enter the committed plan");
    check(feature_reload.save_state(&error), error.c_str());
    ModPackageManager resource_reload(root);
    check(resource_reload.scan(&error), error.c_str());
    check(resource_reload.load_state(&error), error.c_str());
    check(resource_reload.feature_resource_path(
              "resource.mod", "bezel", "artwork") ==
              root / "selected/bezel.png",
          "feature resource paths must survive save/reload");
    check(resource_reload.set_feature_enabled(
              "required-resource.mod", "bezel", true, &error), error.c_str());
    ModResolution resource_required = resource_reload.resolve("SLUS-TEST");
    check(!resource_required.ok,
          "required enabled resources must reject launch while unset");
    check(resource_reload.set_feature_resource_path(
              "required-resource.mod", "bezel", "artwork",
              root / "selected/bezel.png", &error), error.c_str());
    check(resource_reload.resolve("SLUS-TEST").ok,
          "required enabled resources must resolve after selecting a path");

    /* A package-relative default supplies a required folder the package
     * ships; a player selection still wins, and clearing it restores it. */
    const fs::path default_pack = root / "installed/default-resource.mod/1.0.0/pack";
    fs::create_directories(default_pack, ec);
    fs::create_directories(root / "selected/pack", ec);
    write_text(root / "installed/default-resource.mod/1.0.0/manifest.toml",
               "format_version = 5\n"
               "id = \"default-resource.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Default Resource Mod\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"pack\"\n"
               "name = \"Pack\"\n"
               "default_enabled = true\n"
               "[[resource]]\n"
               "feature = \"pack\"\n"
               "id = \"pack\"\n"
               "label = \"Pack folder\"\n"
               "format = \"directory\"\n"
               "default = \"pack\"\n"
               "required = true\n");
    ModPackageManager default_resource(root);
    check(default_resource.scan(&error), error.c_str());
    check(default_resource.feature_resource_path(
              "default-resource.mod", "pack", "pack") == default_pack,
          "an unselected resource must use its package-relative default");
    ModResolution default_resolved = default_resource.resolve("SLUS-TEST");
    const bool default_in_plan = std::any_of(
        default_resolved.resources.begin(), default_resolved.resources.end(),
        [&](const ModResolution::Resource& r) {
            return r.package_id == "default-resource.mod" && r.path == default_pack;
        });
    check(default_in_plan,
          "a required resource with a default must resolve without a selection");
    check(default_resource.set_feature_resource_path(
              "default-resource.mod", "pack", "pack",
              root / "selected/pack", &error), error.c_str());
    check(default_resource.feature_resource_path(
              "default-resource.mod", "pack", "pack") == root / "selected/pack",
          "a selected resource path must override the package default");
    {
        /* Clearing the selection (state.toml holding an empty path, or no
         * entry at all) restores the package default. */
        auto sel = default_resource.selections();
        sel["default-resource.mod"].features["pack"].resources["pack"] = "";
        auto kept = default_resource.exchange_selections(sel);
        check(default_resource.feature_resource_path(
                  "default-resource.mod", "pack", "pack") == default_pack,
              "a cleared selection must restore the package default");
        sel["default-resource.mod"].features["pack"].resources.erase("pack");
        default_resource.exchange_selections(sel);
        check(default_resource.feature_resource_path(
                  "default-resource.mod", "pack", "pack") == default_pack,
              "a removed selection must restore the package default");
        default_resource.exchange_selections(kept);
    }
    {
        /* The default must exist, and its real path must stay inside the
         * package: a shipped symlink pointing outside is not followed. */
        ModPackageManager probe(root);
        fs::remove_all(default_pack, ec);
        check(probe.scan(&error), error.c_str());
        check(probe.feature_resource_path("default-resource.mod", "pack", "pack").empty(),
              "a missing default folder must not count as resolved");
        check(!probe.resolve("SLUS-TEST").ok,
              "a required resource whose default is missing must block launch");
        const fs::path outside = root / "outside-pack";
        fs::create_directories(outside, ec);
        fs::create_directory_symlink(outside, default_pack, ec);
        if (!ec) {
            ModPackageManager linked(root);
            check(linked.scan(&error), error.c_str());
            check(linked.feature_resource_path("default-resource.mod", "pack", "pack").empty(),
                  "a default that is a symlink out of the package must be rejected");
            check(!linked.resolve("SLUS-TEST").ok,
                  "a default escaping the package must not resolve");
            fs::remove(default_pack, ec);
        }
        fs::remove_all(outside, ec);
    }
    fs::remove_all(root / "installed/default-resource.mod", ec);
    {
        /* Format 14: a hidden default-on feature owns a folder beside the
         * executable (default_root = "mods") whose CONTENTS, not path, enter
         * the plan fingerprint (identity = "contents"). */
        const std::string core =
            "format_version = 14\nid = \"core.mod\"\nversion = \"1.0.0\"\nname = \"Core\"\n"
            "resolver = \"declarative\"\n[[target]]\ngame_id = \"SLUS-TEST\"\n"
            "[[feature]]\nid = \"core\"\nname = \"Core\"\ndefault_enabled = true\nhidden = true\n"
            "[[resource]]\nfeature = \"core\"\nid = \"packs\"\nlabel = \"Packs\"\n"
            "format = \"directory\"\ndefault = \"packs\"\ndefault_root = \"mods\"\n";
        const std::string other =
            "format_version = 14\nid = \"other.mod\"\nversion = \"1.0.0\"\nname = \"Other\"\n"
            "resolver = \"declarative\"\n[[target]]\ngame_id = \"SLUS-TEST\"\n"
            "[[feature]]\nid = \"big\"\nname = \"Big\"\nconflicts = [\"core.mod/core\"]\n"
            "[[feature]]\nid = \"needs\"\nname = \"Needs\"\n"
            "[[requirement]]\nfeature = \"needs\"\npackage = \"core.mod\"\nrequires_feature = \"core\"\n";
        const fs::path a = root / "contents-a", b = root / "contents-b";
        for (const fs::path& r : {a, b}) {
            write_text(r / "installed/core.mod/1.0.0/manifest.toml", core + "identity = \"contents\"\n");
            write_text(r / "installed/other.mod/1.0.0/manifest.toml", other);
        }
        const auto plan = [](const fs::path& r) {
            ModPackageManager m(r);
            std::string e;
            m.scan(&e);
            m.load_state(&e);
            return m.resolve("SLUS-TEST");
        };
        const auto packs_of = [](const ModResolution& p) {
            const auto it = std::find_if(p.resources.begin(), p.resources.end(),
                [](const ModResolution::Resource& r) { return r.id == "packs"; });
            return it == p.resources.end() ? nullptr : &*it;
        };
        const ModResolution missing = plan(a);
        check(missing.ok && packs_of(missing) && packs_of(missing)->path == fs::absolute(a / "packs") &&
                  packs_of(missing)->sha256 == sha256_hex({}),
              "a mods-root default resolves while missing and hashes as empty");
        fs::create_directories(a / "packs", ec);
        check(plan(a).fingerprint == missing.fingerprint, "a missing and an empty folder must match");
        write_text(a / "packs/p/pack.toml", "id = \"p\"\n");
        write_text(b / "packs/p/pack.toml", "id = \"p\"\n");
        const ModResolution one = plan(a);
        check(one.ok && one.fingerprint != missing.fingerprint, "a pack must change the fingerprint");
        check(plan(b).fingerprint == one.fingerprint,
              "the same packs under another root must give the same fingerprint");
        write_text(a / "packs/p/pack.toml", "id = \"q\"\n");
        const std::string changed = plan(a).fingerprint;
        check(changed != one.fingerprint, "one changed byte must change the fingerprint");
        fs::rename(a / "packs/p/pack.toml", a / "packs/p/pack2.toml", ec);
        const std::string renamed = plan(a).fingerprint;
        check(renamed != one.fingerprint && renamed != changed, "a rename must change the fingerprint");
#ifdef _WIN32
        /* A file name holding a lone UTF-16 surrogate (NTFS allows it) used to
         * throw out of the hash ("locale not supported"); it is hashed now. */
        {
            const fs::path odd = a / "packs/p" / std::wstring(L"odd\xD800.txt");
            std::ofstream(odd, std::ios::binary) << "x";
            const ModResolution with_odd = plan(a);
            check(fs::exists(odd, ec) && with_odd.ok && with_odd.fingerprint != renamed,
                  "a file name with a lone surrogate is hashed, not thrown on");
            check(plan(a).fingerprint == with_odd.fingerprint, "the odd name hashes the same every time");
            fs::remove(odd, ec);
            check(plan(a).fingerprint == renamed, "removing it gives the fingerprint back");
        }
        /* A file no one else can read, or a folder no one else can list (another program holds it open with no
         * sharing), used to fail the whole resolve. It is hashed as "<path>\0unreadable\n": the resolve succeeds,
         * the identity changes, and the same every time. */
        {
            const fs::path held = a / "packs/p/held.txt", dir = a / "packs/p/held_dir";
            write_text(held, "x");
            write_text(dir / "inner.txt", "y");
            const std::string readable = plan(a).fingerprint;
            HANDLE hf = CreateFileW(held.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            const ModResolution file_held = plan(a);
            check(hf != INVALID_HANDLE_VALUE && file_held.ok && file_held.fingerprint != readable,
                  "an unreadable file resolves and changes the fingerprint");
            check(plan(a).fingerprint == file_held.fingerprint, "an unreadable file hashes the same every time");
            HANDLE hd = CreateFileW(dir.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                                    nullptr);
            const ModResolution dir_held = plan(a);
            check(hd != INVALID_HANDLE_VALUE && dir_held.ok && dir_held.fingerprint != file_held.fingerprint,
                  "an unlistable folder resolves and changes the fingerprint");
            check(plan(a).fingerprint == dir_held.fingerprint, "an unlistable folder hashes the same every time");
            CloseHandle(hf);
            CloseHandle(hd);
            check(plan(a).fingerprint == readable, "readable again, the fingerprint is back");
            fs::remove(held, ec);
            fs::remove_all(dir, ec);
            check(plan(a).fingerprint == renamed, "removing them gives the fingerprint back");
        }
        /* A file that opens but reads short (another program holds a byte-range lock on it) used to fail the resolve
         * too. It is the same unreadable entry, and the folder's hash is exactly the documented formula: each
         * readable file "<path>\0<size>\n<bytes>", an unreadable one "<path>\0unreadable\n", in path order. */
        {
            const fs::path c = root / "contents-c";
            write_text(c / "installed/core.mod/1.0.0/manifest.toml", core + "identity = \"contents\"\n");
            write_text(c / "installed/other.mod/1.0.0/manifest.toml", other);
            write_text(c / "packs/p/a.txt", "ab");
            write_text(c / "packs/p/locked.bin", std::string(100, 'z'));
            HANDLE h = CreateFileW((c / "packs/p/locked.bin").c_str(), GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            OVERLAPPED ov{};
            const bool locked = h != INVALID_HANDLE_VALUE &&
                                LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 100, 0, &ov);
            const std::string marked = std::string("p/a.txt") + '\0' + "2\nab" + "p/locked.bin" + '\0' + "unreadable\n";
            const ModResolution short_read = plan(c);
            check(locked && short_read.ok && packs_of(short_read) &&
                      packs_of(short_read)->sha256 == sha256_hex(std::vector<uint8_t>(marked.begin(), marked.end())),
                  "a file that reads short is hashed as \"<path>\\0unreadable\\n\", and the resolve succeeds");
            if (locked) UnlockFileEx(h, 0, 100, 0, &ov);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            const std::string whole = std::string("p/a.txt") + '\0' + "2\nab" + "p/locked.bin" + '\0' + "100\n" +
                                      std::string(100, 'z');
            const ModResolution readable_again = plan(c);
            check(readable_again.ok && packs_of(readable_again) &&
                      packs_of(readable_again)->sha256 == sha256_hex(std::vector<uint8_t>(whole.begin(), whole.end())),
                  "readable again, it is hashed whole");
            fs::remove_all(c, ec);
        }
#endif
        /* Past the byte cap (PSX_MOD_FOLDER_HASH_MAX_BYTES, far above any real folder) the resolve fails with an error
         * naming the folder, before a byte is read. */
        {
            const fs::path big = a / "packs/p/big.bin";
            std::ofstream(big, std::ios::binary).put('x');
            fs::resize_file(big, PSX_MOD_FOLDER_HASH_MAX_BYTES + 1, ec);
            const ModResolution over = plan(a);
            const std::string errors = over.errors.empty() ? std::string() : over.errors.front();
            check(!ec && !over.ok && errors.find("more than") != std::string::npos &&
                      errors.find("packs") != std::string::npos,
                  "a folder past the byte cap fails the resolve with a clear error");
            fs::remove(big, ec);
            check(plan(a).ok, "under the cap again, it resolves");
        }
        /* Without identity = "contents" the path still enters, as before. */
        for (const fs::path& r : {a, b})
            write_text(r / "installed/core.mod/1.0.0/manifest.toml", core);
        check(plan(a).fingerprint != plan(b).fingerprint, "identity = \"path\" keeps the path in the fingerprint");
        /* The hidden default-on feature: on with no state; gives way, unsaved,
         * to a conflicting feature the player enabled; a stale explicit off
         * turns it off; a [[requirement]] forces it on over that. */
        {
            ModPackageManager m(a);
            std::string e;
            check(m.scan(&e) && m.load_state(&e), e.c_str());
            check(packs_of(m.resolve("SLUS-TEST")) != nullptr, "a hidden default-on feature is active");
            check(m.set_feature_enabled("other.mod", "big", true, &e), e.c_str());
            const ModResolution with_big = m.resolve("SLUS-TEST");
            check(with_big.ok && !packs_of(with_big), "a default-on feature gives way to a conflict");
            check(m.save_state(&e), e.c_str());
            std::ifstream in(a / "state.toml");
            const std::string saved((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            check(saved.find("\"core\"") == std::string::npos, "giving way writes nothing for it");
            check(m.set_feature_enabled("other.mod", "big", false, &e), e.c_str());
            check(packs_of(m.resolve("SLUS-TEST")) != nullptr, "it is back once the conflict is off");
        }
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"core.mod\"\nid = \"core\"\nenabled = false\n");
        check(!packs_of(plan(a)), "a stale explicit off turns it off");
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"core.mod\"\nid = \"core\"\nenabled = false\n"
                   "[[feature]]\npackage_id = \"other.mod\"\nid = \"needs\"\nenabled = true\n");
        check(packs_of(plan(a)) != nullptr, "a requirement re-enables it over a stale off");
        /* The requiring feature has an edition that needs the conflicting
         * feature: with both ticked the edition runs and the default-on
         * feature, left at its default, still gives way. A package that gave
         * way is left out of the fingerprint. */
        write_text(a / "installed/other.mod/1.0.0/manifest.toml", other +
                   "[[feature]]\nid = \"needs-big\"\nname = \"Needs (big)\"\nhidden = true\n"
                   "edition_of = \"other.mod/needs\"\n"
                   "[[constraint]]\nfeature = \"needs-big\"\nkind = \"requires_feature\"\nrequires_feature = \"big\"\n");
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"other.mod\"\nid = \"needs\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"other.mod\"\nid = \"big\"\nenabled = true\n");
        const ModResolution edition = plan(a);
        check(edition.ok && !packs_of(edition), "an edition replacing the requirer lets the core give way");
        /* The same with a stale explicit off (once a known hole). Requirements
         * and editions settle together, so the replaced feature's requirement
         * is not derived: the default-on feature stays off and nothing runs
         * beside the feature it conflicts with. */
        const auto core_implicit = [](const ModResolution& r) {
            return std::any_of(r.implicit_features.begin(), r.implicit_features.end(),
                [](const ModResolution::ImplicitFeature& f) {
                    return f.package_id == "core.mod" && f.feature_id == "core"; });
        };
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"other.mod\"\nid = \"needs\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"other.mod\"\nid = \"big\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"core.mod\"\nid = \"core\"\nenabled = false\n");
        const ModResolution closed = plan(a);
        check(closed.ok && !packs_of(closed) && !core_implicit(closed),
              "stale off + requirement replaced by its edition: the feature stays off, no implicit entry");
        /* A requirement that derives a feature beside one it conflicts with
         * refuses the plan, naming both, instead of running them together. */
        write_text(a / "installed/other.mod/1.0.0/manifest.toml", other);
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"other.mod\"\nid = \"needs\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"other.mod\"\nid = \"big\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"core.mod\"\nid = \"core\"\nenabled = false\n");
        const ModResolution derived_conflict = plan(a);
        const bool named = std::any_of(derived_conflict.diagnostics.begin(), derived_conflict.diagnostics.end(),
            [](const ModResolution::Diagnostic& d) {
                return d.resource == "feature-conflict" &&
                       ((d.package_id == "core.mod" && d.other_feature_id == "big") ||
                        (d.other_package_id == "core.mod" && d.feature_id == "big"));
            });
        check(!derived_conflict.ok && core_implicit(derived_conflict) && named,
              "a requirement deriving a feature beside its conflict refuses the plan with the conflict diagnostic");
        /* A requires_feature [[constraint]] cannot name another package's
         * feature, so it is no substitute for the cross-package requirement. */
        write_text(a / "installed/other.mod/1.0.0/manifest.toml", other +
                   "[[constraint]]\nfeature = \"needs\"\nkind = \"requires_feature\"\nrequires_feature = \"core\"\n");
        {
            ModPackageManager m(a);
            std::string e;
            m.scan(&e);
            const bool rejected = std::any_of(m.scan_errors().begin(), m.scan_errors().end(),
                [](const std::string& msg) { return msg.find("unknown feature") != std::string::npos; });
            check(rejected, "a requires_feature constraint naming another package's feature is rejected");
        }
        write_text(a / "installed/other.mod/1.0.0/manifest.toml", other);
        write_text(a / "state.toml",
                   "format_version = 2\n[[feature]]\npackage_id = \"other.mod\"\nid = \"big\"\nenabled = true\n");
        const ModResolution gave_way = plan(a);
        fs::rename(a / "installed/core.mod", a / "core.mod.away", ec);
        const ModResolution absent = plan(a);
        check(gave_way.ok && absent.ok && absent.fingerprint == gave_way.fingerprint,
              "a package that gave way leaves the fingerprint as if it were absent");
        fs::rename(a / "core.mod.away", a / "installed/core.mod", ec);
        /* Format gate and kind gate. */
        write_text(a / "installed/core.mod/1.0.0/manifest.toml",
                   "format_version = 13" + core.substr(core.find('\n')) + "identity = \"contents\"\n");
        {
            ModPackageManager m(a);
            std::string e;
            m.scan(&e);
            check(!m.scan_errors().empty(), "default_root/identity need format 14");
        }
        fs::remove_all(a, ec);
        fs::remove_all(b, ec);
    }
    {
        /* An isolated package's save-state identity (savestate_fingerprint):
         * a resource with no verified identity (a file the player picked)
         * enters by its declared id, never its path, so it cannot stop an
         * isolated session and moving the game folder renames no slot; a
         * contents-identified folder still enters by its hash, so a state
         * taken under one pack set is never offered under another. */
        const std::string core =
            "format_version = 14\nid = \"core.mod\"\nversion = \"1.0.0\"\nname = \"Core\"\n"
            "resolver = \"declarative\"\nsave_compatibility = \"isolated\"\n[[target]]\ngame_id = \"SLUS-TEST\"\n"
            "[[feature]]\nid = \"core\"\nname = \"Core\"\ndefault_enabled = true\nhidden = true\n"
            "[[resource]]\nfeature = \"core\"\nid = \"packs\"\nlabel = \"Packs\"\n"
            "format = \"directory\"\ndefault = \"packs\"\ndefault_root = \"mods\"\nidentity = \"contents\"\n";
        const std::string art =
            "format_version = 14\nid = \"art.mod\"\nversion = \"1.0.0\"\nname = \"Art\"\n"
            "resolver = \"declarative\"\n[[target]]\ngame_id = \"*\"\n"
            "[[feature]]\nid = \"art\"\nname = \"Art\"\n"
            "[[resource]]\nfeature = \"art\"\nid = \"image\"\nlabel = \"Image\"\nformat = \"file\"\n";
        const fs::path a = root / "scope-a", b = root / "scope-b";
        const auto state_of = [](const fs::path& r, bool with_art) {
            std::string s = "format_version = 2\n";
            if (with_art)
                s += "[[feature]]\npackage_id = \"art.mod\"\nid = \"art\"\nenabled = true\n"
                     "[feature.resources]\nimage = \"" + (r / "image.png").generic_string() + "\"\n";
            return s;
        };
        for (const fs::path& r : {a, b}) {
            write_text(r / "installed/core.mod/1.0.0/manifest.toml", core);
            write_text(r / "installed/art.mod/1.0.0/manifest.toml", art);
            write_text(r / "packs/p/pack.toml", "id = \"p\"\n");
            write_text(r / "image.png", "png");
            write_text(r / "state.toml", state_of(r, true));
        }
        const auto plan = [](const fs::path& r) {
            ModPackageManager m(r);
            std::string e;
            m.scan(&e);
            m.load_state(&e);
            return m.resolve("SLUS-TEST");
        };
        const ModResolution pa = plan(a), pb = plan(b);
        const auto unverified = std::find_if(pa.resources.begin(), pa.resources.end(),
            [](const ModResolution::Resource& r) { return r.id == "image"; });
        check(pa.ok && pb.ok && unverified != pa.resources.end() && !unverified->bytes &&
                  !unverified->content_identity && !unverified->host_only,
              "the picked image is an unverified, guest-visible resource");
        check(pa.fingerprint != pb.fingerprint, "the plan fingerprint still holds the picked file's path");
        check(pa.savestate_fingerprint.size() == 64 && pa.savestate_fingerprint == pb.savestate_fingerprint,
              "the save-state identity holds no path: the same mods under another folder share their slots");
        write_text(b / "packs/p/pack.toml", "id = \"q\"\n");
        check(plan(b).savestate_fingerprint != pa.savestate_fingerprint,
              "another pack set gives another save-state identity: its states are never offered");
        write_text(a / "state.toml", state_of(a, false));
        const ModResolution verified = plan(a);
        check(verified.ok && verified.savestate_fingerprint == verified.fingerprint,
              "with every resource verified the save-state identity is the fingerprint: existing slots keep their names");
        fs::remove_all(a, ec);
        fs::remove_all(b, ec);
    }
    {
        const fs::path unsafe_root = root / "unsafe-default";
        write_text(unsafe_root / "installed/unsafe.mod/1.0.0/manifest.toml",
                   "format_version = 5\n"
                   "id = \"unsafe.mod\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Unsafe\"\n"
                   "resolver = \"declarative\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n"
                   "[[feature]]\n"
                   "id = \"pack\"\n"
                   "name = \"Pack\"\n"
                   "[[resource]]\n"
                   "feature = \"pack\"\n"
                   "id = \"pack\"\n"
                   "label = \"Pack folder\"\n"
                   "format = \"directory\"\n"
                   "default = \"../outside\"\n");
        ModPackageManager unsafe(unsafe_root);
        unsafe.scan(&error);
        check(!unsafe.scan_errors().empty(),
              "an unsafe resource default must be reported by the scan");
        check(unsafe.feature_resource_path("unsafe.mod", "pack", "pack").empty(),
              "a resource default outside the package must be rejected");
    }

    write_text(root / "packages/parametric.mod/1.0.0/manifest.toml",
               "format_version = 3\n"
               "id = \"parametric.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Parametric\"\n"
               "resolver = \"declarative\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"numeric\"\n"
               "name = \"Numeric\"\n"
               "[[feature]]\n"
               "id = \"numeric-collision\"\n"
               "name = \"Numeric Collision\"\n"
               "[[option]]\n"
               "feature = \"numeric\"\n"
               "id = \"byte\"\n"
               "label = \"Byte\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 255\n"
               "step = 1\n"
               "default = 7\n"
               "[[option]]\n"
               "feature = \"numeric\"\n"
               "id = \"word\"\n"
               "label = \"Word\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 65534\n"
               "step = 1\n"
               "default = 4660\n"
               "[[option]]\n"
               "feature = \"numeric\"\n"
               "id = \"dword\"\n"
               "label = \"Dword\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 4294967295\n"
               "step = 1\n"
               "default = 305419896\n"
               "[[option]]\n"
               "feature = \"numeric\"\n"
               "id = \"split\"\n"
               "label = \"Split\"\n"
               "type = \"integer\"\n"
               "min = 200000\n"
               "max = 600000\n"
               "step = 1\n"
               "default = 425984\n"
               "[[option]]\n"
               "feature = \"numeric-collision\"\n"
               "id = \"byte\"\n"
               "label = \"Byte\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 255\n"
               "default = 8\n"
               "[[constraint]]\n"
               "feature = \"numeric\"\n"
               "kind = \"ordered_integer\"\n"
               "direction = \"nondecreasing\"\n"
               "options = [\"byte\", \"word\", \"dword\"]\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500032\n"
               "expected = \"00\"\n"
               "replace_from = { option = \"byte\", encoding = \"u8\" }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500033\n"
               "expected = \"07\"\n"
               "replace_from = { option = \"byte\", encoding = \"u8\" }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500034\n"
               "expected = \"0000\"\n"
               "replace_from = { option = \"word\", encoding = \"u16le\", addend = 1 }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500036\n"
               "expected = \"00000000\"\n"
               "replace_from = { option = \"dword\", encoding = \"u32le\" }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500040\n"
               "expected = \"0000aabb\"\n"
               "replace_from = { option = \"word\", encoding = \"u16le\", offset = 0 }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500048\n"
               "expected = \"0600013c00802134\"\n"
               "replace_from = { option = \"split\", encoding = \"mips_lui_ori_u32\", omit_when_default = true }\n"
               "[[patch]]\n"
               "feature = \"numeric\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500056\n"
               "expected = \"0400013c00202134\"\n"
               "replace_from = { option = \"split\", encoding = \"mips_lui_ori_u32\", omit_when_default = true }\n"
               "[[patch]]\n"
               "feature = \"numeric-collision\"\n"
               "target = \"main_exe\"\n"
               "address = 2147500032\n"
               "expected = \"00\"\n"
               "replace_from = { option = \"byte\", encoding = \"u8\" }\n");
    check(feature_reload.scan(&error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "parametric.mod", "numeric", true, &error), error.c_str());
    check(!feature_reload.set_feature_option(
              "parametric.mod", "numeric", "byte", "+7", &error),
          "integer options must reject a leading plus");
    check(!feature_reload.set_feature_option(
              "parametric.mod", "numeric", "byte", "07", &error),
          "integer options must reject noncanonical leading zeroes");
    ModResolution parametric = feature_reload.resolve("SLUS-TEST");
    const auto numeric_write = [&](uint64_t location)
        -> const ModResolution::Write* {
        const auto found = std::find_if(
            parametric.writes.begin(), parametric.writes.end(),
            [&](const ModResolution::Write& write) {
                return write.package_id == "parametric.mod" &&
                       write.location == location;
            });
        return found == parametric.writes.end() ? nullptr : &*found;
    };
    const ModResolution::Write* byte_write = numeric_write(0x80004000ull);
    const ModResolution::Write* noop_write = numeric_write(0x80004001ull);
    const ModResolution::Write* word_write = numeric_write(0x80004002ull);
    const ModResolution::Write* dword_write = numeric_write(0x80004004ull);
    const ModResolution::Write* guarded_word_write =
        numeric_write(0x80004008ull);
    check(parametric.ok && byte_write &&
              byte_write->replacement == std::vector<uint8_t>({7}),
          "u8 replace_from must encode the selected value");
    check(!noop_write,
          "replace_from equal to the stock guard must elide the no-op write");
    check(word_write &&
              word_write->replacement == std::vector<uint8_t>({0x35, 0x12}),
          "u16le replace_from must apply addend and encode little-endian");
    check(dword_write &&
              dword_write->replacement ==
                  std::vector<uint8_t>({0x78, 0x56, 0x34, 0x12}),
          "u32le replace_from must encode little-endian");
    check(guarded_word_write &&
              guarded_word_write->replacement ==
                  std::vector<uint8_t>({0x34, 0x12, 0xaa, 0xbb}),
          "replace_from must preserve guarded bytes outside its value field");
    check(!numeric_write(0x80004010ull) &&
              !numeric_write(0x80004018ull),
          "omit_when_default must suppress every split-immediate site");
    const std::string parametric_fingerprint = parametric.fingerprint;
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "byte", "9", &error),
          error.c_str());
    check(!feature_reload.set_feature_option(
              "parametric.mod", "numeric", "word", "5", &error),
          "enabled ordered integer features must reject inverted values");
    ModResolution changed_parametric = feature_reload.resolve("SLUS-TEST");
    check(changed_parametric.ok &&
              changed_parametric.fingerprint != parametric_fingerprint,
          "changing a generated integer must change the plan fingerprint");
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "split", "200000", &error),
          error.c_str());
    ModResolution split_parametric = feature_reload.resolve("SLUS-TEST");
    const auto split_write = [&](uint64_t location)
        -> const ModResolution::Write* {
        const auto found = std::find_if(
            split_parametric.writes.begin(), split_parametric.writes.end(),
            [&](const ModResolution::Write& write) {
                return write.package_id == "parametric.mod" &&
                       write.location == location;
            });
        return found == split_parametric.writes.end() ? nullptr : &*found;
    };
    check(split_write(0x80004010ull) &&
              split_write(0x80004010ull)->replacement ==
                  std::vector<uint8_t>({
                      0x03, 0x00, 0x01, 0x3c,
                      0x40, 0x0d, 0x21, 0x34}) &&
              split_write(0x80004018ull) &&
              split_write(0x80004018ull)->replacement ==
                  std::vector<uint8_t>({
                      0x03, 0x00, 0x01, 0x3c,
                      0x40, 0x0d, 0x21, 0x34}),
          "typed MIPS split encodings must update every guarded pair");
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "split", "270336", &error),
          error.c_str());
    ModResolution partial_stock_split =
        feature_reload.resolve("SLUS-TEST");
    check(std::count_if(
              partial_stock_split.writes.begin(),
              partial_stock_split.writes.end(),
              [](const ModResolution::Write& write) {
                  return write.package_id == "parametric.mod" &&
                         (write.location == 0x80004010ull ||
                          write.location == 0x80004018ull);
              }) == 2,
          "a nondefault split value must retain ownership of a pair whose "
          "replacement happens to equal stock");
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "split", "425984", &error),
          error.c_str());
    check(feature_reload.set_feature_enabled(
              "parametric.mod", "numeric-collision", true, &error),
          error.c_str());
    check(!feature_reload.resolve("SLUS-TEST").ok,
          "different generated values at one guarded byte must collide");
    check(feature_reload.set_feature_enabled(
              "parametric.mod", "numeric-collision", false, &error),
          error.c_str());
    check(feature_reload.set_feature_enabled(
              "parametric.mod", "numeric", false, &error), error.c_str());
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "word", "0", &error),
          "disabled features may retain an invalid draft");
    check(!feature_reload.set_feature_enabled(
              "parametric.mod", "numeric", true, &error),
          "an invalid ordered integer draft must block feature enablement");
    check(feature_reload.set_feature_option(
              "parametric.mod", "numeric", "word", "4660", &error),
          error.c_str());
    check(feature_reload.set_feature_enabled(
              "parametric.mod", "numeric", true, &error), error.c_str());
    check(feature_reload.save_state(&error), error.c_str());
    ModPackageManager parametric_reload(root);
    check(parametric_reload.scan(&error), error.c_str());
    check(parametric_reload.load_state(&error), error.c_str());
    check(parametric_reload.feature_option_value(
              "parametric.mod", "numeric", "byte") == "9" &&
              parametric_reload.resolve("SLUS-TEST").fingerprint ==
                  changed_parametric.fingerprint,
          "generated integer state and fingerprint must survive reload");

    write_text(root / "packages/requires.mod/1.0.0/manifest.toml",
               "format_version = 4\n"
               "id = \"requires.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Requires\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"prereq\"\n"
               "name = \"Prerequisite\"\n"
               "[[feature]]\n"
               "id = \"dependent\"\n"
               "name = \"Dependent\"\n"
               "[[feature]]\n"
               "id = \"optioned-dependent\"\n"
               "name = \"Optioned Dependent\"\n"
               "[[option]]\n"
               "feature = \"prereq\"\n"
               "id = \"availability\"\n"
               "label = \"Available in\"\n"
               "type = \"choice\"\n"
               "default = \"main\"\n"
               "[[option.choice]]\n"
               "value = \"main\"\n"
               "label = \"Main Stages\"\n"
               "[[option.choice]]\n"
               "value = \"everywhere\"\n"
               "label = \"Everywhere\"\n"
               "[[constraint]]\n"
               "feature = \"dependent\"\n"
               "kind = \"requires_feature\"\n"
               "requires_feature = \"prereq\"\n"
               "[[constraint]]\n"
               "feature = \"optioned-dependent\"\n"
               "kind = \"requires_feature\"\n"
               "requires_feature = \"prereq\"\n"
               "requires_option = \"availability\"\n"
               "requires_value = \"everywhere\"\n");
    check(parametric_reload.scan(&error), error.c_str());
    check(parametric_reload.set_feature_enabled(
              "requires.mod", "dependent", true, &error), error.c_str());
    check(parametric_reload.feature_enabled("requires.mod", "prereq") &&
              parametric_reload.feature_enabled("requires.mod", "dependent"),
          "enabling a dependent feature must auto-enable its prerequisite");
    check(parametric_reload.set_feature_enabled(
              "requires.mod", "optioned-dependent", true, &error),
          error.c_str());
    check(parametric_reload.feature_enabled(
              "requires.mod", "optioned-dependent") &&
              parametric_reload.feature_option_value(
                  "requires.mod", "prereq", "availability") == "everywhere",
          "enabling an optioned dependent must auto-select the required "
          "prerequisite value");
    check(parametric_reload.set_feature_option(
              "requires.mod", "prereq", "availability", "main", &error),
          error.c_str());
    check(parametric_reload.feature_enabled("requires.mod", "prereq") &&
              parametric_reload.feature_enabled("requires.mod", "dependent") &&
              !parametric_reload.feature_enabled(
                  "requires.mod", "optioned-dependent"),
          "weakening a prerequisite option must disable invalid dependents");
    check(parametric_reload.set_feature_enabled(
              "requires.mod", "prereq", false, &error), error.c_str());
    check(!parametric_reload.feature_enabled("requires.mod", "prereq") &&
              !parametric_reload.feature_enabled("requires.mod", "dependent"),
          "disabling a prerequisite must disable downstream dependents");

    const auto reject_parametric_manifest =
        [&](const std::string& name, const std::string& body) {
            const fs::path path = root / (name + ".toml");
            write_text(path, body);
            ModPackage rejected;
            return !ModPackageManager::read_manifest(path, rejected, &error);
        };
    const std::string dynamic_prelude =
        "id=\"bad.dynamic\"\nversion=\"1.0.0\"\nname=\"Bad\"\n"
        "[[target]]\ngame_id=\"SLUS-TEST\"\n"
        "[[feature]]\nid=\"bad\"\nname=\"Bad\"\n"
        "[[option]]\nfeature=\"bad\"\nid=\"value\"\nlabel=\"Value\"\n"
        "type=\"integer\"\nmin=0\nmax=255\ndefault=1\n";
    check(reject_parametric_manifest(
              "dynamic-v1",
              "format_version=1\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"00\"\n"
                  "replace_from={option=\"value\",encoding=\"u8\"}\n"),
          "format 1 manifests must reject replace_from");
    check(reject_parametric_manifest(
              "dynamic-both",
              "format_version=2\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"00\"\nreplace=\"01\"\n"
                  "replace_from={option=\"value\",encoding=\"u8\"}\n"),
          "a patch must reject simultaneous replace and replace_from");
    check(reject_parametric_manifest(
              "dynamic-width",
              "format_version=2\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"0000\"\n"
                  "replace_from={option=\"value\",encoding=\"u8\",offset=2}\n"),
          "replace_from value must stay inside the expected guard");
    check(reject_parametric_manifest(
              "dynamic-overflow",
              "format_version=2\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"00\"\n"
                  "replace_from={option=\"value\",encoding=\"u8\",addend=1}\n"),
          "the full option range plus addend must fit its encoding");
    check(reject_parametric_manifest(
              "dynamic-unknown",
              "format_version=2\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"00\"\n"
                  "replace_from={option=\"value\",encoding=\"u8\",shift=1}\n"),
          "replace_from must reject unknown transform fields");
    check(reject_parametric_manifest(
              "dynamic-mips-v2",
              "format_version=2\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"0600013c00802134\"\n"
                  "replace_from={option=\"value\","
                  "encoding=\"mips_lui_ori_u32\"}\n"),
          "typed MIPS pairs must require package format 3");
    check(reject_parametric_manifest(
              "dynamic-mips-unlinked",
              "format_version=3\n" + dynamic_prelude +
                  "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
                  "address=2147487744\nexpected=\"0600013c00802234\"\n"
                  "replace_from={option=\"value\","
                  "encoding=\"mips_lui_ori_u32\"}\n"),
          "typed MIPS pairs must reject unlinked registers");
    check(reject_parametric_manifest(
              "constraint-inverted-default",
              "format_version=3\n"
              "id=\"bad.dynamic\"\nversion=\"1.0.0\"\nname=\"Bad\"\n"
              "[[target]]\ngame_id=\"SLUS-TEST\"\n"
              "[[feature]]\nid=\"bad\"\nname=\"Bad\"\n"
              "[[option]]\nfeature=\"bad\"\nid=\"low\"\nlabel=\"Low\"\n"
              "type=\"integer\"\nmin=0\nmax=10\ndefault=8\n"
              "[[option]]\nfeature=\"bad\"\nid=\"high\"\nlabel=\"High\"\n"
              "type=\"integer\"\nmin=0\nmax=10\ndefault=2\n"
              "[[constraint]]\nfeature=\"bad\"\n"
              "kind=\"ordered_integer\"\ndirection=\"nondecreasing\"\n"
              "options=[\"low\",\"high\"]\n"),
          "ordered integer defaults must satisfy their constraint");
    check(reject_parametric_manifest(
              "dynamic-step-default",
              "format_version=2\n"
              "id=\"bad.dynamic\"\nversion=\"1.0.0\"\nname=\"Bad\"\n"
              "[[target]]\ngame_id=\"SLUS-TEST\"\n"
              "[[feature]]\nid=\"bad\"\nname=\"Bad\"\n"
              "[[option]]\nfeature=\"bad\"\nid=\"value\"\nlabel=\"Value\"\n"
              "type=\"integer\"\nmin=0\nmax=10\nstep=2\ndefault=3\n"),
          "integer defaults must align to their declared step");

    write_text(root / "packages/sparse.mod/1.0.0/manifest.toml",
               "format_version = 4\n"
               "id = \"sparse.mod\"\n"
               "version = \"1.0.0\"\n"
               "name = \"Sparse Fields\"\n"
               "[[target]]\n"
               "game_id = \"SLUS-TEST\"\n"
               "[[feature]]\n"
               "id = \"timing\"\n"
               "name = \"Timing\"\n"
               "[[feature]]\n"
               "id = \"cancellable\"\n"
               "name = \"Cancellable\"\n"
               "[[feature]]\n"
               "id = \"collision\"\n"
               "name = \"Collision\"\n"
               "[[feature]]\n"
               "id = \"guard-mismatch\"\n"
               "name = \"Guard Mismatch\"\n"
               "[[feature]]\n"
               "id = \"predicates\"\n"
               "name = \"Predicates\"\n"
               "[[option]]\n"
               "feature = \"timing\"\n"
               "id = \"frames\"\n"
               "label = \"Frames\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 99\n"
               "default = 2\n"
               "[[option]]\n"
               "feature = \"predicates\"\n"
               "id = \"value\"\n"
               "label = \"Value\"\n"
               "type = \"integer\"\n"
               "min = 0\n"
               "max = 10\n"
               "default = 5\n"
               "[[patch]]\n"
               "feature = \"timing\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508224\n"
               "expected = \"02000132\"\n"
               "fields = [{ offset = 0, option = \"frames\", encoding = \"u8\" }]\n"
               "when_integer = { option = \"frames\", op = \"gt\", value = 0 }\n"
               "[[patch]]\n"
               "feature = \"timing\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508224\n"
               "expected = \"02000132\"\n"
               "fields = [{ offset = 0, replace = \"01\" }, "
               "{ offset = 2, replace = \"00\" }]\n"
               "when_integer = { option = \"frames\", op = \"eq\", value = 0 }\n"
               "[[patch]]\n"
               "feature = \"cancellable\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508224\n"
               "expected = \"02000132\"\n"
               "fields = [{ offset = 1, replace = \"42\" }]\n"
               "[[patch]]\n"
               "feature = \"collision\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508224\n"
               "expected = \"02000132\"\n"
               "fields = [{ offset = 0, replace = \"09\" }]\n"
               "[[patch]]\n"
               "feature = \"guard-mismatch\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508224\n"
               "expected = \"03000132\"\n"
               "fields = [{ offset = 3, replace = \"33\" }]\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508480\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"eq\", value = 5 }\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508481\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"ne\", value = 5 }\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508482\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"lt\", value = 6 }\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508483\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"le\", value = 5 }\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508484\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"gt\", value = 4 }\n"
               "[[patch]]\n"
               "feature = \"predicates\"\n"
               "target = \"main_exe\"\n"
               "address = 2147508485\n"
               "expected = \"00\"\n"
               "fields = [{ replace = \"01\" }]\n"
               "when_integer = { option = \"value\", op = \"ge\", value = 5 }\n");
    check(feature_reload.scan(&error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "timing", true, &error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "cancellable", true, &error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "predicates", true, &error), error.c_str());
    check(feature_reload.set_feature_option(
              "sparse.mod", "timing", "frames", "5", &error),
          error.c_str());
    ModResolution sparse_positive = feature_reload.resolve("SLUS-TEST");
    const auto sparse_writes_at = [&](const ModResolution& plan,
                                      uint64_t location) {
        return std::count_if(
            plan.writes.begin(), plan.writes.end(),
            [&](const ModResolution::Write& write) {
                return write.package_id == "sparse.mod" &&
                       write.location == location;
            });
    };
    check(sparse_positive.ok &&
              sparse_writes_at(sparse_positive, 0x80006000ull) == 2,
          "adjacent sparse fields in one guarded record must compose");
    const auto timing_write = std::find_if(
        sparse_positive.writes.begin(), sparse_positive.writes.end(),
        [](const ModResolution::Write& write) {
            return write.package_id == "sparse.mod" &&
                   write.feature_id == "timing" &&
                   write.location == 0x80006000ull;
        });
    check(timing_write != sparse_positive.writes.end() &&
              timing_write->expected ==
                  std::vector<uint8_t>({2, 0, 1, 0x32}) &&
              timing_write->replacement.empty() &&
              timing_write->fields.size() == 1 &&
              timing_write->fields[0].offset == 0 &&
              timing_write->fields[0].replacement ==
                  std::vector<uint8_t>({5}),
          "sparse resolution must retain the complete guard but own only "
          "declared fields");
    check(std::count_if(
              sparse_positive.writes.begin(),
              sparse_positive.writes.end(),
              [](const ModResolution::Write& write) {
                  return write.package_id == "sparse.mod" &&
                         write.feature_id == "predicates";
              }) == 5,
          "eq/ne/lt/le/gt/ge predicates must resolve with typed integer "
          "semantics");
    const std::string sparse_positive_fingerprint =
        sparse_positive.fingerprint;
    check(feature_reload.set_feature_option(
              "sparse.mod", "timing", "frames", "0", &error),
          error.c_str());
    ModResolution sparse_zero = feature_reload.resolve("SLUS-TEST");
    const auto zero_timing = std::find_if(
        sparse_zero.writes.begin(), sparse_zero.writes.end(),
        [](const ModResolution::Write& write) {
            return write.package_id == "sparse.mod" &&
                   write.feature_id == "timing";
        });
    check(sparse_zero.ok && zero_timing != sparse_zero.writes.end() &&
              zero_timing->fields.size() == 2 &&
              zero_timing->fields[0].offset == 0 &&
              zero_timing->fields[0].replacement ==
                  std::vector<uint8_t>({1}) &&
              zero_timing->fields[1].offset == 2 &&
              zero_timing->fields[1].replacement ==
                  std::vector<uint8_t>({0}) &&
              sparse_zero.fingerprint != sparse_positive_fingerprint,
          "zero and nonzero conditional sparse plans must own their exact "
          "distinct fields and fingerprints");
    check(feature_reload.set_feature_option(
              "sparse.mod", "timing", "frames", "2", &error),
          error.c_str());
    ModResolution sparse_stock = feature_reload.resolve("SLUS-TEST");
    check(sparse_stock.ok &&
              sparse_writes_at(sparse_stock, 0x80006000ull) == 1,
          "stock-equal sparse fields must elide only their own no-op while "
          "an adjacent feature remains active");
    check(feature_reload.set_feature_option(
              "sparse.mod", "timing", "frames", "5", &error),
          error.c_str());
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "collision", true, &error), error.c_str());
    check(!feature_reload.resolve("SLUS-TEST").ok,
          "different sparse replacements for one owned byte must collide");
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "collision", false, &error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "guard-mismatch", true, &error), error.c_str());
    check(!feature_reload.resolve("SLUS-TEST").ok,
          "overlapping complete guards with incompatible expected bytes "
          "must fail before runtime");
    check(feature_reload.set_feature_enabled(
              "sparse.mod", "guard-mismatch", false, &error),
          error.c_str());

    const std::string sparse_prelude =
        "id=\"bad.sparse\"\nversion=\"1.0.0\"\nname=\"Bad\"\n"
        "[[target]]\ngame_id=\"SLUS-TEST\"\n"
        "[[feature]]\nid=\"bad\"\nname=\"Bad\"\n"
        "[[option]]\nfeature=\"bad\"\nid=\"value\"\nlabel=\"Value\"\n"
        "type=\"integer\"\nmin=0\nmax=10\nstep=2\ndefault=2\n";
    const std::string sparse_patch =
        "[[patch]]\nfeature=\"bad\"\ntarget=\"main_exe\"\n"
        "address=2147487744\nexpected=\"00000000\"\n";
    check(reject_parametric_manifest(
              "sparse-v3",
              "format_version=3\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\"}]\n"),
          "sparse fields must require format 4");
    check(reject_parametric_manifest(
              "sparse-empty",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[]\n"),
          "sparse fields must not be empty");
    check(reject_parametric_manifest(
              "sparse-both",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "replace=\"01000000\"\n"
                  "fields=[{offset=0,replace=\"01\"}]\n"),
          "sparse fields must be mutually exclusive with full replace");
    check(reject_parametric_manifest(
              "sparse-overlap",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"0102\"},"
                  "{offset=1,replace=\"03\"}]\n"),
          "sparse fields must reject overlapping owned ranges");
    check(reject_parametric_manifest(
              "sparse-bounds",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=4,replace=\"01\"}]\n"),
          "sparse fields must stay inside the complete guard");
    check(reject_parametric_manifest(
              "sparse-mixed",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\",option=\"value\","
                  "encoding=\"u8\"}]\n"),
          "one sparse field must not mix literal and dynamic forms");
    check(reject_parametric_manifest(
              "sparse-overflow",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,option=\"value\",encoding=\"u8\","
                  "addend=250}]\n"),
          "sparse dynamic field ranges plus addends must fit encoding");
    check(reject_parametric_manifest(
              "sparse-predicate-op",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\"}]\n"
                  "when_integer={option=\"value\",op=\"between\",value=2}\n"),
          "typed integer predicates must reject unknown operations");
    check(reject_parametric_manifest(
              "sparse-predicate-feature",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\"}]\n"
                  "when_integer={option=\"missing\",op=\"eq\",value=2}\n"),
          "typed integer predicates must reference same-feature integers");
    check(reject_parametric_manifest(
              "sparse-predicate-bounds",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\"}]\n"
                  "when_integer={option=\"value\",op=\"gt\",value=11}\n"),
          "typed integer predicate constants must stay in option bounds");
    check(reject_parametric_manifest(
              "sparse-predicate-step",
              "format_version=4\n" + sparse_prelude + sparse_patch +
                  "fields=[{offset=0,replace=\"01\"}]\n"
                  "when_integer={option=\"value\",op=\"eq\",value=3}\n"),
          "typed equality predicates must use selectable values");

    const std::vector<uint8_t> overlay_a = {1, 2, 3, 4};
    const std::vector<uint8_t> overlay_b = {8, 9};
    const std::vector<uint8_t> overlay_c = {3, 4, 7};
    const std::string overlay_disc_hash(64, '4');
    write_bytes(root / "packages/overlay.mod/1.0.0/assets/a.bin", overlay_a);
    write_bytes(root / "packages/overlay.mod/1.0.0/assets/b.bin", overlay_b);
    write_bytes(root / "packages/overlay.mod/1.0.0/assets/c.bin", overlay_c);
    write_text(root / "packages/overlay.mod/1.0.0/manifest.toml",
               manifest("overlay.mod", "1.0.0",
                   "disc_sha256 = \"" + overlay_disc_hash + "\"\n"
                   "[[feature]]\n"
                   "id = \"asset-a\"\n"
                   "name = \"Asset A\"\n"
                   "[[feature]]\n"
                   "id = \"asset-b\"\n"
                   "name = \"Asset B\"\n"
                   "[[feature]]\n"
                   "id = \"asset-c\"\n"
                   "name = \"Asset C\"\n"
                   "[[overlay]]\n"
                   "feature = \"asset-a\"\n"
                   "target = \"disc_raw\"\n"
                   "offset = 100\n"
                   "file = \"assets/a.bin\"\n"
                   "sha256 = \"" + sha256_hex(overlay_a) + "\"\n"
                   "[[overlay]]\n"
                   "feature = \"asset-b\"\n"
                   "target = \"disc_raw\"\n"
                   "offset = 102\n"
                   "file = \"assets/b.bin\"\n"
                   "sha256 = \"" + sha256_hex(overlay_b) + "\"\n"
                   "[[overlay]]\n"
                   "feature = \"asset-c\"\n"
                   "target = \"disc_raw\"\n"
                   "offset = 102\n"
                   "file = \"assets/c.bin\"\n"
                   "sha256 = \"" + sha256_hex(overlay_c) + "\"\n"));
    check(feature_reload.scan(&error), error.c_str());
    const ModPackage* overlay_package =
        feature_reload.selected_package("overlay.mod");
    check(overlay_package && overlay_package->overlays.size() == 3 &&
              overlay_package->overlays[0].size == overlay_a.size(),
          "manifest scan must verify and retain overlay metadata");
    check(feature_reload.set_feature_enabled(
              "overlay.mod", "asset-a", true, &error), error.c_str());
    check(feature_reload.set_feature_enabled(
              "overlay.mod", "asset-c", true, &error), error.c_str());
    ModResolution overlay_compatible =
        feature_reload.resolve("SLUS-TEST", {}, overlay_disc_hash);
    check(overlay_compatible.ok && overlay_compatible.overlays.size() == 2,
          "partially overlapping file overlays with matching payload bytes "
          "must compose");
    check(feature_reload.set_feature_enabled(
              "overlay.mod", "asset-b", true, &error), error.c_str());
    ModResolution overlay_collision =
        feature_reload.resolve("SLUS-TEST", {}, overlay_disc_hash);
    check(!overlay_collision.ok &&
              overlay_collision.diagnostics.size() == 1 &&
              overlay_collision.diagnostics[0].feature_id == "asset-b" &&
              overlay_collision.diagnostics[0].other_feature_id == "asset-a",
          "overlapping file overlays must identify both owning features");
    check(feature_reload.set_feature_enabled(
              "overlay.mod", "asset-b", false, &error), error.c_str());
    ModResolution one_overlay =
        feature_reload.resolve("SLUS-TEST", {}, overlay_disc_hash);
    check(one_overlay.ok && one_overlay.overlays.size() == 2 &&
              one_overlay.overlays[0].payload == overlay_a &&
              one_overlay.overlays[1].payload == overlay_c,
          "compatible enabled overlay payloads must remain in the plan");

    write_text(root / "feature-derived.toml",
               manifest("bad.derived", "1.0.0",
                   "\n[[feature]]\n"
                   "id = \"bad\"\n"
                   "name = \"Bad\"\n"
                   "[[derived_disc]]\n"
                   "patch = \"bad.xdelta3\"\n"
                   "patch_sha256 = \"0000000000000000000000000000000000000000000000000000000000000000\"\n"
                   "output_size = 1\n"
                   "output_sha256 = \"1111111111111111111111111111111111111111111111111111111111111111\"\n"));
    ModPackage feature_derived;
    check(!ModPackageManager::read_manifest(
              root / "feature-derived.toml", feature_derived, &error),
          "feature-style packages must reject derived-disc operations");

    {
        const std::string sha_a(64, 'a');
        const std::string sha_b(64, 'b');
        write_bytes(root / "delta/assets/remaster.bps", {'B', 'P', 'S', '1'});
        const auto delta_manifest = [&](int format_version,
                                        const std::string& delta) {
            std::string text = manifest("delta.mod", "1.0.0",
                "\n[[feature]]\n"
                "id = \"remaster\"\n"
                "name = \"Remaster\"\n"
                "[[disc_delta]]\n" + delta);
            text.replace(text.find("format_version = 1"), 18,
                         "format_version = " + std::to_string(format_version));
            write_text(root / "delta/manifest.toml", text);
            ModPackage parsed;
            const bool ok = ModPackageManager::read_manifest(
                root / "delta/manifest.toml", parsed, &error);
            return ok ? parsed.disc_deltas.size() : (size_t)0;
        };
        const std::string body =
            "feature = \"remaster\"\nformat = \"bps\"\n";
        const std::string file = "file = \"assets/remaster.bps\"\n";
        const std::string hashes =
            "source_sha256 = \"" + sha_a + "\"\n"
            "target_sha256 = \"" + sha_b + "\"\n";
        check(delta_manifest(12, body + file + hashes) == 1,
              "a format-12 disc delta must parse");
        check(delta_manifest(11, body + file + hashes) == 0,
              "disc deltas must require format_version 12");
        check(delta_manifest(12,
                  "feature = \"missing\"\nformat = \"bps\"\n" + file +
                  hashes) == 0,
              "a disc delta must belong to a declared feature");
        check(delta_manifest(12,
                  "feature = \"remaster\"\nformat = \"ips\"\n" + file +
                  hashes) == 0,
              "only BPS disc deltas are accepted");
        check(delta_manifest(12,
                  body + "file = \"../remaster.bps\"\n" + hashes) == 0,
              "a disc delta path must stay inside the package");
        check(delta_manifest(12,
                  body + "file = \"assets/absent.bps\"\n" + hashes) == 0,
              "a disc delta must ship its patch");
        check(delta_manifest(12, body + file +
                  "source_sha256 = \"" + sha_a + "\"\n"
                  "target_sha256 = \"" + sha_a + "\"\n") == 0,
              "a disc delta must change the image");
        check(delta_manifest(12, body + file +
                  "source_sha256 = \"" + std::string(64, 'A') + "\"\n"
                  "target_sha256 = \"" + sha_b + "\"\n") == 0,
              "disc delta hashes must be lowercase SHA-256");
    }

    {
        /* Feature-level conflicts: alpha.mod/big names two beta features;
         * beta names nothing back, so this also proves symmetry. */
        const fs::path conflict_root = root / "feature-conflicts";
        const auto feature_package = [](const std::string& id,
                                        const std::string& features) {
            return "format_version = 12\n"
                   "id = \"" + id + "\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"" + id + "\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n" + features;
        };
        write_text(conflict_root / "packages/alpha.mod/1.0.0/manifest.toml",
                   feature_package("alpha.mod",
                       "[[feature]]\nid = \"big\"\nname = \"Big Overhaul\"\n"
                       "conflicts = [\"beta.mod/one\", \"beta.mod/two\"]\n"
                       "[[feature]]\nid = \"keep\"\nname = \"Keep\"\n"));
        write_text(conflict_root / "packages/beta.mod/1.0.0/manifest.toml",
                   feature_package("beta.mod",
                       "[[feature]]\nid = \"one\"\nname = \"One\"\n"
                       "[[feature]]\nid = \"two\"\nname = \"Two\"\n"
                       "[[feature]]\nid = \"three\"\nname = \"Three\"\n"));
        ModPackageManager mods(conflict_root);
        check(mods.scan(&error) && mods.load_state(&error), error.c_str());
        for (const char* id : {"one", "two", "three"})
            check(mods.set_feature_enabled("beta.mod", id, true, &error),
                  error.c_str());
        check(mods.set_feature_enabled("alpha.mod", "keep", true, &error),
              error.c_str());

        std::vector<std::pair<std::string, std::string>> turned_off;
        check(mods.set_feature_enabled("alpha.mod", "big", true, &error,
                                       &turned_off),
              error.c_str());
        check(mods.feature_enabled("alpha.mod", "big") &&
                  !mods.feature_enabled("beta.mod", "one") &&
                  !mods.feature_enabled("beta.mod", "two") &&
                  mods.feature_enabled("beta.mod", "three") &&
                  mods.feature_enabled("alpha.mod", "keep"),
              "enabling a feature must turn off exactly its conflicts");
        check(turned_off.size() == 2 &&
                  turned_off[0] == std::make_pair(std::string("beta.mod"),
                                                  std::string("one")) &&
                  turned_off[1] == std::make_pair(std::string("beta.mod"),
                                                  std::string("two")),
              "auto-disabled features must be reported");
        check(mods.resolve("SLUS-TEST").ok,
              "the auto-resolved selection must resolve");

        check(mods.set_feature_enabled("beta.mod", "one", true, &error,
                                       &turned_off),
              error.c_str());
        check(mods.feature_enabled("beta.mod", "one") &&
                  !mods.feature_enabled("alpha.mod", "big") &&
                  turned_off.size() == 1 &&
                  turned_off[0].first == "alpha.mod" &&
                  turned_off[0].second == "big",
              "conflicts must be symmetric: last action wins");
        check(mods.set_feature_enabled("beta.mod", "three", true, &error,
                                       &turned_off) &&
                  turned_off.empty(),
              "a non-conflicting toggle must turn nothing off");

        check(mods.save_state(&error), error.c_str());
        ModPackageManager reloaded(conflict_root);
        check(reloaded.scan(&error) && reloaded.load_state(&error),
              error.c_str());
        check(reloaded.feature_enabled("beta.mod", "one") &&
                  !reloaded.feature_enabled("beta.mod", "two") &&
                  !reloaded.feature_enabled("alpha.mod", "big"),
              "auto-disabled features must persist through state.toml");

        /* A default-on feature the player never set gives way to a conflict,
         * and saves nothing, so it is back when the other is turned off. */
        {
            const fs::path yield_root = root / "default-yields";
            write_text(yield_root / "packages/big.mod/1.0.0/manifest.toml",
                       feature_package("big.mod",
                           "[[feature]]\nid = \"big\"\nname = \"Big\"\n"
                           "conflicts = [\"fix.mod/fix\"]\n"));
            write_text(yield_root / "packages/fix.mod/1.0.0/manifest.toml",
                       feature_package("fix.mod",
                           "[[feature]]\nid = \"fix\"\nname = \"Fix\"\n"
                           "default_enabled = true\n"));
            const auto on = [](const ModResolution& plan) {
                return std::any_of(plan.ordered.begin(), plan.ordered.end(),
                    [](const ModPackage* p) { return p->id == "fix.mod"; });
            };
            write_text(yield_root / "state.toml",
                       "format_version = 2\n\n[[feature]]\npackage_id = \"big.mod\"\n"
                       "id = \"big\"\nenabled = true\n");
            ModPackageManager old_state(yield_root);
            check(old_state.scan(&error) && old_state.load_state(&error), error.c_str());
            ModResolution plan = old_state.resolve("SLUS-TEST");
            check(plan.errors.empty() && !on(plan),
                  "a state from before the default must launch, with it off");
            check(old_state.set_feature_enabled("big.mod", "big", false, &error), error.c_str());
            plan = old_state.resolve("SLUS-TEST");
            check(plan.errors.empty() && on(plan),
                  "it must come back when the other is turned off");
            std::vector<std::pair<std::string, std::string>> yield_off;
            check(old_state.set_feature_enabled("big.mod", "big", true, &error, &yield_off) &&
                      yield_off.empty() && old_state.resolve("SLUS-TEST").errors.empty(),
                  "ticking the other must leave it unset and still launch");
            check(old_state.set_feature_enabled("fix.mod", "fix", true, &error, &yield_off) &&
                      !old_state.feature_enabled("big.mod", "big") &&
                      old_state.resolve("SLUS-TEST").errors.empty(),
                  "ticking it from its default must turn the other off: the last action wins");
        }

        /* An edition runs in place of the feature it is the edition of while
         * its own requires_feature chain is on, with the player's options. */
        {
            const fs::path ed_root = root / "editions";
            const std::string level =
                "[[option]]\nfeature = \"%F\"\nid = \"level\"\nlabel = \"Level\"\n"
                "type = \"choice\"\ndefault = \"a\"\n"
                "[[option.choice]]\nvalue = \"a\"\nlabel = \"A\"\n"
                "[[option.choice]]\nvalue = \"b\"\nlabel = \"B\"\n";
            const auto with_feature = [&](const std::string& f) {
                std::string s = level;
                s.replace(s.find("%F"), 2, f);
                return s;
            };
            write_text(ed_root / "packages/base.mod/1.0.0/manifest.toml",
                       feature_package("base.mod",
                           "[[feature]]\nid = \"drops\"\nname = \"Drops\"\n" +
                           with_feature("drops")));
            std::string ed = feature_package("ed.mod",
                "[[feature]]\nid = \"core\"\nname = \"Core\"\n"
                "[[feature]]\nid = \"drops15\"\nname = \"Drops (core)\"\nhidden = true\n"
                "edition_of = \"base.mod/drops\"\n" + with_feature("drops15") +
                "[[constraint]]\nfeature = \"drops15\"\nkind = \"requires_feature\"\n"
                "requires_feature = \"core\"\n");
            ed.replace(ed.find("format_version = 12"), 19, "format_version = 13");
            write_text(ed_root / "packages/ed.mod/1.0.0/manifest.toml", ed);
            const auto sel_on = [](const ModResolution& plan, const std::string& pkg,
                                   const std::string& f) {
                const auto p = plan.selections.find(pkg);
                if (p == plan.selections.end()) return false;
                const auto q = p->second.features.find(f);
                return q != p->second.features.end() && q->second.has_enabled &&
                       q->second.enabled;
            };
            write_text(ed_root / "state.toml",
                       "format_version = 2\n\n[[feature]]\npackage_id = \"base.mod\"\n"
                       "id = \"drops\"\nenabled = true\nvalues = { level = \"b\" }\n");
            ModPackageManager eds(ed_root);
            check(eds.scan(&error) && eds.load_state(&error), error.c_str());
            ModResolution plan = eds.resolve("SLUS-TEST");
            check(plan.errors.empty() && sel_on(plan, "base.mod", "drops") &&
                      !sel_on(plan, "ed.mod", "drops15"),
                  "without its chain the edition must stay out of the way");
            check(eds.set_feature_enabled("ed.mod", "core", true, &error), error.c_str());
            plan = eds.resolve("SLUS-TEST");
            const auto implicit = std::any_of(
                plan.implicit_features.begin(), plan.implicit_features.end(),
                [](const ModResolution::ImplicitFeature& f) {
                    return f.package_id == "ed.mod" && f.feature_id == "drops15";
                });
            check(plan.errors.empty() && !sel_on(plan, "base.mod", "drops") &&
                      sel_on(plan, "ed.mod", "drops15") && implicit &&
                      plan.selections["ed.mod"].features["drops15"].values["level"] == "b",
                  "with its chain on the edition must run instead, with the player's option");
            check(eds.feature_enabled("base.mod", "drops") &&
                      !eds.feature_enabled("ed.mod", "drops15"),
                  "the swap must not be saved: the player's checkbox stays as it was");
            /* Netplay: a peer adopts the host's selection (not its derived plan)
             * and resolves it itself. It must reach the same plan. */
            {
                ModPackageManager peer(ed_root);
                check(peer.scan(&error), error.c_str());
                const auto own = peer.exchange_selections(eds.selections());
                const ModResolution peer_plan = peer.resolve("SLUS-TEST");
                check(peer_plan.errors.empty() && peer_plan.fingerprint == plan.fingerprint &&
                          sel_on(peer_plan, "ed.mod", "drops15") &&
                          !sel_on(peer_plan, "base.mod", "drops"),
                      "a peer resolving the host's selection must derive the same edition and fingerprint");
                peer.exchange_selections(own);
            }
            check(eds.set_feature_enabled("base.mod", "drops", false, &error), error.c_str());
            plan = eds.resolve("SLUS-TEST");
            check(plan.errors.empty() && !sel_on(plan, "ed.mod", "drops15"),
                  "the edition must go when its original is turned off");

            /* An edition in its original's own package, gated by another
             * package's feature through an unconditional [[requirement]]. */
            std::string mp = feature_package("map.mod",
                "[[feature]]\nid = \"map\"\nname = \"Map\"\n"
                "[[feature]]\nid = \"map15\"\nname = \"Map (core)\"\nhidden = true\n"
                "edition_of = \"map.mod/map\"\n"
                "[[requirement]]\nfeature = \"map15\"\npackage = \"ed.mod\"\n"
                "requires_feature = \"core\"\n");
            mp.replace(mp.find("format_version = 12"), 19, "format_version = 13");
            write_text(ed_root / "packages/map.mod/1.0.0/manifest.toml", mp);
            ModPackageManager maps(ed_root);
            check(maps.scan(&error) && maps.load_state(&error), error.c_str());
            check(maps.set_feature_enabled("map.mod", "map", true, &error), error.c_str());
            check(maps.set_feature_enabled("ed.mod", "core", false, &error), error.c_str());
            plan = maps.resolve("SLUS-TEST");
            check(plan.errors.empty() && sel_on(plan, "map.mod", "map") &&
                      !sel_on(plan, "map.mod", "map15"),
                  "a same-package edition must wait for the feature it requires");
            check(maps.set_feature_enabled("ed.mod", "core", true, &error), error.c_str());
            plan = maps.resolve("SLUS-TEST");
            check(plan.errors.empty() && !sel_on(plan, "map.mod", "map") &&
                      sel_on(plan, "map.mod", "map15") && maps.feature_enabled("map.mod", "map"),
                  "with that feature on, the same-package edition must run in its place");
        }

        /* A hand-edited state.toml with both sides on gets a named
         * diagnostic, not a bare refusal. */
        write_text(conflict_root / "state.toml",
                   "format_version = 2\n"
                   "[[feature]]\npackage_id = \"alpha.mod\"\n"
                   "id = \"big\"\nenabled = true\n"
                   "[[feature]]\npackage_id = \"beta.mod\"\n"
                   "id = \"one\"\nenabled = true\n");
        check(reloaded.load_state(&error), error.c_str());
        const ModResolution clash = reloaded.resolve("SLUS-TEST");
        const bool named = std::any_of(
            clash.diagnostics.begin(), clash.diagnostics.end(),
            [](const ModResolution::Diagnostic& d) {
                return d.package_id == "alpha.mod" && d.feature_id == "big" &&
                       d.other_package_id == "beta.mod" &&
                       d.other_feature_id == "one" &&
                       d.message.find("Big Overhaul") != std::string::npos &&
                       d.message.find("One") != std::string::npos;
            });
        check(!clash.ok && named && clash.errors.size() == 1 &&
                  clash.errors[0].find("alpha.mod/big (Big Overhaul) "
                                       "conflicts with beta.mod/one (One)") !=
                      std::string::npos,
              "both-enabled conflicting features must be named in a "
              "diagnostic and error");

        ModPackage parsed;
        write_text(conflict_root / "old.toml",
                   "format_version = 11\nid = \"old.mod\"\nversion = \"1.0.0\"\n"
                   "name = \"Old\"\n[[target]]\ngame_id = \"SLUS-TEST\"\n"
                   "[[feature]]\nid = \"a\"\nname = \"A\"\n"
                   "conflicts = [\"beta.mod/one\"]\n");
        check(!ModPackageManager::read_manifest(
                  conflict_root / "old.toml", parsed, &error),
              "feature conflicts must require format_version 12");
        write_text(conflict_root / "malformed.toml",
                   feature_package("bad.mod",
                       "[[feature]]\nid = \"a\"\nname = \"A\"\n"
                       "conflicts = [\"beta.mod\"]\n"));
        check(!ModPackageManager::read_manifest(
                  conflict_root / "malformed.toml", parsed, &error),
              "a feature conflict must name package_id/feature_id");
        write_text(conflict_root / "self.toml",
                   feature_package("bad.mod",
                       "[[feature]]\nid = \"a\"\nname = \"A\"\n"
                       "conflicts = [\"bad.mod/a\"]\n"));
        check(!ModPackageManager::read_manifest(
                  conflict_root / "self.toml", parsed, &error),
              "a feature must not conflict with itself");
    }

    ModPackage invalid;
    write_text(root / "bad.toml",
               "format_version=1\nid=\"../bad\"\nversion=\"1.0.0\"\nname=\"Bad\"\n"
               "[[target]]\ngame_id=\"SLUS-TEST\"\n");
    check(!ModPackageManager::read_manifest(root / "bad.toml", invalid, &error),
          "unsafe package id must be rejected");

    /* Catalog roots. mods/bundled is build output that every build wipes and
     * re-stages; mods/installed belongs to the launcher and a build never
     * touches it. Before the split both lived in mods/packages, so a rebuild
     * deleted every mod the player had installed. */
    {
        const fs::path split_root = root / "split";
        /* Pre-split layout: a build-staged package and a player install,
         * indistinguishable in the same tree. */
        write_text(split_root / "packages/psx.builtin/1.0.0/manifest.toml",
                   manifest("psx.builtin", "1.0.0"));
        write_text(split_root / "packages/player.mod/1.0.0/manifest.toml",
                   manifest("player.mod", "1.0.0"));
        /* The current build has already staged its own copy of the builtin. */
        write_text(split_root / "bundled/psx.builtin/1.0.0/manifest.toml",
                   manifest("psx.builtin", "1.0.0"));

        ModPackageManager split(split_root);
        check(split.scan(&error), error.c_str());
        check(!fs::exists(split_root / "packages"),
              "the legacy mods/packages tree must be migrated away");
        check(fs::exists(split_root / "installed/player.mod/1.0.0/manifest.toml"),
              "a player-installed package must migrate into mods/installed");
        check(!fs::exists(split_root / "installed/psx.builtin"),
              "a package the build also staged must not migrate to installed");
        check(split.packages().at("psx.builtin").at("1.0.0").origin ==
                  ModPackageOrigin::Bundled,
              "a package under mods/bundled must be Bundled");
        check(split.packages().at("player.mod").at("1.0.0").origin ==
                  ModPackageOrigin::Installed,
              "a migrated player package must be Installed");

        check(!split.remove_version("psx.builtin", "1.0.0", &error),
              "a bundled package must not be removable");

        /* What a rebuild does: wipe bundled/ and re-stage it. The player's
         * installed catalog must survive untouched. */
        fs::remove_all(split_root / "bundled", ec);
        write_text(split_root / "bundled/psx.builtin/1.0.0/manifest.toml",
                   manifest("psx.builtin", "1.0.0"));
        ModPackageManager rebuilt(split_root);
        check(rebuilt.scan(&error), error.c_str());
        check(rebuilt.packages().count("player.mod") == 1,
              "a rebuild must not delete a player-installed package");
        check(rebuilt.packages().count("psx.builtin") == 1,
              "a rebuild must re-stage the bundled catalog");

        /* An installed package of the same id shadows the bundled one, and
         * says so rather than winning silently. */
        write_text(split_root / "installed/psx.builtin/1.0.0/manifest.toml",
                   manifest("psx.builtin", "1.0.0"));
        ModPackageManager shadowed(split_root);
        check(shadowed.scan(&error), error.c_str());
        const ModPackage& shadow =
            shadowed.packages().at("psx.builtin").at("1.0.0");
        check(shadow.origin == ModPackageOrigin::Installed &&
                  shadow.shadows_bundled,
              "an installed package must shadow the bundled one and record it");

        /* A manifest that cannot be parsed must be named, never skipped in
         * silence -- an author's typo used to produce a mod that simply did
         * not exist, with nothing anywhere explaining why. */
        write_text(split_root / "installed/broken.mod/1.0.0/manifest.toml",
                   "format_version = 5\nid = \"broken.mod\"\n");
        ModPackageManager broken(split_root);
        check(broken.scan(&error), error.c_str());
        check(broken.packages().count("broken.mod") == 0,
              "an unparseable package must not load");
        check(std::any_of(broken.scan_errors().begin(),
                          broken.scan_errors().end(),
                          [](const std::string& e) {
                              return e.find("broken.mod") != std::string::npos;
                          }),
              "an unparseable manifest must be reported by scan_errors()");
    }

    /* Channels. A feature carries its own maturity: a package is the trust and
     * installation boundary, and tying the two forced a whole catalog down to
     * the maturity of its least finished feature. */
    {
        const fs::path chan_root = root / "channel";
        const std::string mixed =
            "format_version = 6\n"
            "id = \"chan.mod\"\n"
            "version = \"1.0.0\"\n"
            "name = \"Channel Mod\"\n"
            "[[target]]\n"
            "game_id = \"SLUS-TEST\"\n"
            "[[feature]]\n"
            "id = \"solid\"\n"
            "name = \"Solid\"\n"
            "[[feature]]\n"
            "id = \"rough\"\n"
            "name = \"Rough\"\n"
            "channel = \"experimental\"\n"
            "[[feature]]\n"
            "id = \"probe\"\n"
            "name = \"Probe\"\n"
            "channel = \"developer\"\n"
            "[[option]]\n"
            "feature = \"probe\"\n"
            "id = \"depth\"\n"
            "label = \"Depth\"\n"
            "type = \"boolean\"\n"
            "default = \"false\"\n";
        write_text(chan_root / "bundled/chan.mod/1.0.0/manifest.toml", mixed);

        /* A local build sees all three. */
        ModPackageManager local(chan_root);
        local.set_developer_channel_visible(true);
        check(local.scan(&error), error.c_str());
        const ModPackage& all = local.packages().at("chan.mod").at("1.0.0");
        check(all.features.size() == 3, "a local build must see every channel");
        check(all.features[0].channel == ModChannel::Stable &&
                  all.features[1].channel == ModChannel::Experimental &&
                  all.features[2].channel == ModChannel::Developer,
              "each feature must carry its own channel");

        /* A release build must not carry the developer feature at all --
         * absent, not hidden -- nor the options that only served it. */
        ModPackageManager shipped(chan_root);
        shipped.set_developer_channel_visible(false);
        check(shipped.scan(&error), error.c_str());
        const ModPackage& published = shipped.packages().at("chan.mod").at("1.0.0");
        check(published.features.size() == 2,
              "a release build must drop developer-channel features");
        check(std::none_of(published.features.begin(), published.features.end(),
                           [](const ModFeature& f) { return f.id == "probe"; }),
              "the developer feature must be absent from a release build");
        check(std::none_of(published.options.begin(), published.options.end(),
                           [](const ModOption& o) { return o.feature_id == "probe"; }),
              "options serving a dropped feature must go with it");
        check(published.features[1].channel == ModChannel::Experimental,
              "an experimental feature still ships");

        /* A package whose every feature is developer-channel simply is not
         * there on a release build, rather than listing with nothing in it. */
        write_text(chan_root / "bundled/dev.only/1.0.0/manifest.toml",
                   "format_version = 6\n"
                   "id = \"dev.only\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Dev Only\"\n"
                   "channel = \"developer\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n"
                   "[[feature]]\n"
                   "id = \"instrument\"\n"
                   "name = \"Instrument\"\n");
        ModPackageManager dev_only(chan_root);
        dev_only.set_developer_channel_visible(false);
        check(dev_only.scan(&error), error.c_str());
        check(dev_only.packages().count("dev.only") == 0,
              "a developer-only package must not load in a release build");
        ModPackageManager dev_seen(chan_root);
        dev_seen.set_developer_channel_visible(true);
        check(dev_seen.scan(&error), error.c_str());
        check(dev_seen.packages().count("dev.only") == 1,
              "a developer-only package must load in a local build");
        check(dev_seen.packages().at("dev.only").at("1.0.0")
                  .features[0].channel == ModChannel::Developer,
              "a feature must inherit its package's channel by default");

        /* The key is version-gated like every other format addition, and only
         * the three names are accepted. */
        ModPackage rejected;
        write_text(chan_root / "v5-feature-channel.toml",
                   "format_version = 5\n"
                   "id = \"old.mod\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Old\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n"
                   "[[feature]]\n"
                   "id = \"f\"\n"
                   "name = \"F\"\n"
                   "channel = \"experimental\"\n");
        check(!ModPackageManager::read_manifest(
                  chan_root / "v5-feature-channel.toml", rejected, &error),
              "a per-feature channel must require format_version 6");
        write_text(chan_root / "bad-channel.toml",
                   "format_version = 6\n"
                   "id = \"bad.mod\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Bad\"\n"
                   "channel = \"beta\"\n"
                   "[[target]]\n"
                   "game_id = \"SLUS-TEST\"\n"
                   "[[feature]]\n"
                   "id = \"f\"\n"
                   "name = \"F\"\n");
        check(!ModPackageManager::read_manifest(
                  chan_root / "bad-channel.toml", rejected, &error),
              "an unknown channel name must be rejected");
    }

    /* A stale state.toml naming a package the catalog no longer holds: a
     * framework builtin the title now excludes (EXCLUDE_BUILTIN_MODS), a
     * developer package a release stripped, or one the player deleted. The
     * selection must be dormant -- not a launch error the player cannot clear
     * from a Mods page that no longer lists the package, never applied, and
     * never silently thrown away. */
    {
        const fs::path stale_root = root / "stale";
        const std::string kept =
            "format_version = 5\n"
            "id = \"kept.mod\"\n"
            "version = \"1.0.0\"\n"
            "name = \"Kept\"\n"
            "[[target]]\n"
            "game_id = \"*\"\n"
            "[[feature]]\n"
            "id = \"on\"\n"
            "name = \"On\"\n"
            "[[patch]]\n"
            "feature = \"on\"\n"
            "target = \"main_exe\"\n"
            "address = 2147487744\n"
            "expected = \"01 02 03 04\"\n"
            "replace = \"05 06 07 08\"\n";
        write_text(stale_root / "bundled/kept.mod/1.0.0/manifest.toml", kept);
        write_text(stale_root / "state.toml",
                   "format_version = 2\n"
                   "\n[[package]]\nid = \"kept.mod\"\n"
                   "\n[[package]]\nid = \"psx.enhancement.fast-loading\"\n"
                   "\n[[package]]\nid = \"psx.presentation.bezel\"\n"
                   "version = \"1.0.0\"\n"
                   "\n[[feature]]\npackage_id = \"kept.mod\"\nid = \"on\"\n"
                   "enabled = true\n"
                   "\n[[feature]]\npackage_id = \"psx.enhancement.fast-loading\"\n"
                   "id = \"fast-loading\"\nenabled = true\n"
                   "[feature.values]\nmultiplier = \"8\"\n"
                   "\n[[feature]]\npackage_id = \"psx.presentation.bezel\"\n"
                   "id = \"bezel\"\nenabled = true\n"
                   "[feature.resources]\nartwork = \"C:/art.png\"\n");

        ModPackageManager stale(stale_root);
        check(stale.scan(&error), error.c_str());
        check(stale.load_state(&error), error.c_str());
        const ModResolution plan = stale.resolve("SLUS-TEST");
        check(plan.ok, "a selection naming an absent package must not fail resolution");
        check(plan.ordered.size() == 1 && plan.ordered[0]->id == "kept.mod",
              "only the present, enabled package may enter the plan");
        check(plan.writes.size() == 1,
              "the present package's operations must still resolve");
        const std::vector<std::string> dormant = stale.dormant_selections();
        check(dormant.size() == 2 &&
                  std::find(dormant.begin(), dormant.end(),
                            "psx.enhancement.fast-loading") != dormant.end() &&
                  std::find(dormant.begin(), dormant.end(),
                            "psx.presentation.bezel") != dormant.end(),
              "both absent packages must be reported as dormant selections");
        check(std::find(dormant.begin(), dormant.end(), "kept.mod") == dormant.end(),
              "a present package is never dormant");
        // Strong title policy also suppresses stale bundles and installed
        // copies. Preserve the user's choice and files for a later re-enable.
        write_text(stale_root / "installed/kept.mod/1.0.0/manifest.toml", kept);
        stale.set_disabled_packages({"kept.mod"});
        check(stale.scan(&error), error.c_str());
        const auto disabled = stale.resolve("SLUS-TEST");
        check(disabled.ok && disabled.ordered.empty() && disabled.writes.empty(),
              "a title-disabled package must not resolve from either catalog");
        check(stale.packages().count("kept.mod") == 0 && stale.dormant_selections().size() == 3,
              "title-disabled packages must be hidden and their saved choices dormant");
        check(fs::exists(stale_root / "bundled/kept.mod/1.0.0/manifest.toml") &&
              fs::exists(stale_root / "installed/kept.mod/1.0.0/manifest.toml"),
              "disabling never deletes catalog files");
        stale.set_disabled_packages({});
        check(stale.scan(&error), error.c_str());

        /* Saving (every launch commit does) must keep the dormant choices. */
        check(stale.save_state(&error), error.c_str());
        ModPackageManager reread(stale_root);
        check(reread.scan(&error), error.c_str());
        check(reread.load_state(&error), error.c_str());
        const auto& sel = reread.selections();
        const auto fast = sel.find("psx.enhancement.fast-loading");
        check(fast != sel.end() &&
                  fast->second.features.count("fast-loading") == 1 &&
                  fast->second.features.at("fast-loading").enabled &&
                  fast->second.features.at("fast-loading").values.at("multiplier") == "8",
              "a dormant selection must survive save_state verbatim");
        const auto bezel = sel.find("psx.presentation.bezel");
        check(bezel != sel.end() && bezel->second.version == "1.0.0" &&
                  bezel->second.features.count("bezel") == 1 &&
                  bezel->second.features.at("bezel").resources.at("artwork") ==
                      "C:/art.png",
              "a dormant pinned version and resource must survive save_state");
        check(reread.resolve("SLUS-TEST").fingerprint == plan.fingerprint,
              "dormant selections must not perturb the plan fingerprint");

        /* When the package comes back, the preserved choice applies again. */
        write_text(stale_root / "bundled/psx.enhancement.fast-loading/1.0.0/manifest.toml",
                   "format_version = 5\n"
                   "id = \"psx.enhancement.fast-loading\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Fast\"\n"
                   "[[target]]\n"
                   "game_id = \"*\"\n"
                   "[[feature]]\n"
                   "id = \"fast-loading\"\n"
                   "name = \"Fast\"\n");
        ModPackageManager restored(stale_root);
        check(restored.scan(&error), error.c_str());
        check(restored.load_state(&error), error.c_str());
        check(restored.feature_enabled("psx.enhancement.fast-loading", "fast-loading"),
              "a restored package must pick its preserved selection back up");
        check(restored.dormant_selections().size() == 1,
              "only the still-absent package remains dormant");
    }

    /* Cross-package implicit requirements ([[requirement]], format 7). A
     * feature's option selection needs a feature of ANOTHER package: the
     * required feature is activated for the session even though it is hidden
     * and off in state.toml, state.toml is never rewritten to include it, and
     * an unmet requirement fails the plan loudly instead of running without
     * it (WipEout 3's Extras = Full needs psx.enhancement.8mb-ram). */
    {
        const fs::path req_root = root / "requirements";
        mod_clear_plugins_for_tests();
        check(mod_register_activation_plugin("test.big-ram", +[]() {}),
              "requirement test plugin must register");
        check(mod_register_activation_plugin("test.mode", +[]() {}),
              "requirement test plugin must register");
        const std::string provider =
            "format_version = 5\n"
            "id = \"test.ram\"\n"
            "version = \"1.2.0\"\n"
            "name = \"Big RAM\"\n"
            "[[target]]\n"
            "game_id = \"*\"\n"
            "[[feature]]\n"
            "id = \"big-ram\"\n"
            "name = \"Big RAM\"\n"
            "default_enabled = false\n"
            "hidden = true\n"
            "[[plugin]]\n"
            "feature = \"big-ram\"\n"
            "id = \"test.big-ram\"\n";
        const auto requiring = [](const std::string& extra) {
            return std::string(
                "format_version = 7\n"
                "id = \"test.mode\"\n"
                "version = \"1.0.0\"\n"
                "name = \"Mode\"\n"
                "[[target]]\n"
                "game_id = \"SLUS-TEST\"\n"
                "[[feature]]\n"
                "id = \"mode\"\n"
                "name = \"Mode\"\n"
                "[[plugin]]\n"
                "feature = \"mode\"\n"
                "id = \"test.mode\"\n"
                "[[option]]\n"
                "feature = \"mode\"\n"
                "id = \"extras\"\n"
                "label = \"Extras\"\n"
                "type = \"choice\"\n"
                "default = \"none\"\n"
                "[[option.choice]]\nvalue = \"none\"\nlabel = \"None\"\n"
                "[[option.choice]]\nvalue = \"enhanced\"\nlabel = \"Enhanced\"\n"
                "[[option.choice]]\nvalue = \"full\"\nlabel = \"Full\"\n"
                "[[requirement]]\n"
                "feature = \"mode\"\n"
                "package = \"test.ram\"\n"
                "requires_feature = \"big-ram\"\n"
                "when = { extras = \"enhanced\" }\n"
                "[[requirement]]\n"
                "feature = \"mode\"\n"
                "package = \"test.ram\"\n"
                "requires_feature = \"big-ram\"\n"
                "when = { extras = \"full\" }\n") + extra;
        };
        write_text(req_root / "bundled/test.ram/1.2.0/manifest.toml", provider);
        write_text(req_root / "bundled/test.mode/1.0.0/manifest.toml",
                   requiring(""));
        /* The player chose Mode = Full and explicitly left Big RAM off. */
        const std::string state_text =
            "format_version = 2\n"
            "\n[[package]]\nid = \"test.mode\"\n"
            "\n[[feature]]\npackage_id = \"test.mode\"\nid = \"mode\"\n"
            "enabled = true\n"
            "[feature.values]\nextras = \"full\"\n"
            "\n[[feature]]\npackage_id = \"test.ram\"\nid = \"big-ram\"\n"
            "enabled = false\n";
        write_text(req_root / "state.toml", state_text);

        const auto has_plugin = [](const ModResolution& plan,
                                   const std::string& id) {
            return std::any_of(plan.plugins.begin(), plan.plugins.end(),
                               [&](const ModResolution::Plugin& plugin) {
                                   return plugin.id == id;
                               });
        };
        const auto has_error = [](const ModResolution& plan,
                                  const std::string& text) {
            return std::any_of(plan.errors.begin(), plan.errors.end(),
                               [&](const std::string& item) {
                                   return item.find(text) != std::string::npos;
                               });
        };

        ModPackageManager req(req_root);
        check(req.scan(&error), error.c_str());
        check(req.scan_errors().empty(), "requirement manifests must parse");
        check(req.load_state(&error), error.c_str());
        const ModResolution full = req.resolve("SLUS-TEST");
        check(full.ok, "an active requirement on a present package must resolve");
        check(has_plugin(full, "test.big-ram"),
              "an active requirement must activate the hidden required "
              "feature even though state.toml disables it");
        check(has_plugin(full, "test.mode"),
              "the requiring feature itself must stay active");
        check(full.implicit_features.size() == 1 &&
                  full.implicit_features[0].package_id == "test.ram" &&
                  full.implicit_features[0].feature_id == "big-ram" &&
                  full.implicit_features[0].required_by_package_id ==
                      "test.mode" &&
                  full.implicit_features[0].required_by_feature_id == "mode",
              "the plan must name the derived activation and what required it");
        check(std::any_of(full.ordered.begin(), full.ordered.end(),
                          [](const ModPackage* p) { return p->id == "test.ram"; }),
              "the required package must enter the ordered plan");
        check(!req.feature_enabled("test.ram", "big-ram"),
              "feature_enabled must keep reporting the player's own choice");
        check(req.feature_implicitly_enabled("test.ram", "big-ram"),
              "feature_implicitly_enabled must report the derived activation");
        check(req.feature_option_value(full, "test.mode", "mode", "extras") ==
                  "full",
              "a plan must answer option values from its own selection");

        /* state.toml is not a record of derived activations. */
        check(req.save_state(&error), error.c_str());
        {
            ModPackageManager reread(req_root);
            check(reread.scan(&error), error.c_str());
            check(reread.load_state(&error), error.c_str());
            const auto ram_sel = reread.selections().find("test.ram");
            check(ram_sel != reread.selections().end() &&
                      ram_sel->second.features.count("big-ram") == 1 &&
                      !ram_sel->second.features.at("big-ram").enabled,
                  "save_state must persist the player's explicit Big RAM = off, "
                  "not the derived activation");
            check(reread.resolve("SLUS-TEST").fingerprint == full.fingerprint,
                  "a re-read state must reproduce the same plan");
        }
        /* With no prior entry at all, save_state must not invent one. */
        write_text(req_root / "state.toml",
                   "format_version = 2\n"
                   "\n[[feature]]\npackage_id = \"test.mode\"\nid = \"mode\"\n"
                   "enabled = true\n"
                   "[feature.values]\nextras = \"enhanced\"\n");
        {
            ModPackageManager fresh(req_root);
            check(fresh.scan(&error), error.c_str());
            check(fresh.load_state(&error), error.c_str());
            const ModResolution enhanced = fresh.resolve("SLUS-TEST");
            check(enhanced.ok && has_plugin(enhanced, "test.big-ram"),
                  "each `when` entry must activate the requirement on its own");
            check(fresh.save_state(&error), error.c_str());
            std::ifstream in(req_root / "state.toml");
            const std::string saved((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
            check(saved.find("test.ram") == std::string::npos,
                  "state.toml must never gain a derived activation");
        }

        /* Condition false: nothing is derived and the plan stays retail. */
        check(req.set_feature_option("test.mode", "mode", "extras", "none",
                                     &error),
              error.c_str());
        const ModResolution none = req.resolve("SLUS-TEST");
        check(none.ok && has_plugin(none, "test.mode") &&
                  !has_plugin(none, "test.big-ram") &&
                  none.implicit_features.empty(),
              "a requirement whose condition is false must not activate");
        check(std::none_of(none.ordered.begin(), none.ordered.end(),
                           [](const ModPackage* p) { return p->id == "test.ram"; }),
              "an unrequired, disabled package must stay out of the plan");
        check(none.fingerprint != full.fingerprint,
              "a derived activation must change the plan fingerprint");
        check(!req.feature_implicitly_enabled("test.ram", "big-ram"),
              "feature_implicitly_enabled must follow the condition");

        /* Requiring feature disabled: its requirements are inert. */
        check(req.set_feature_option("test.mode", "mode", "extras", "full",
                                     &error),
              error.c_str());
        check(req.set_feature_enabled("test.mode", "mode", false, &error),
              error.c_str());
        const ModResolution off = req.resolve("SLUS-TEST");
        check(off.ok && off.plugins.empty() && off.implicit_features.empty(),
              "a disabled feature's requirements must not activate anything");
        check(req.set_feature_enabled("test.mode", "mode", true, &error),
              error.c_str());

        /* The player already enabled it: nothing is derived. */
        check(req.set_feature_enabled("test.ram", "big-ram", true, &error),
              error.c_str());
        const ModResolution chosen = req.resolve("SLUS-TEST");
        check(chosen.ok && has_plugin(chosen, "test.big-ram") &&
                  chosen.implicit_features.empty(),
              "an already-enabled required feature is not an implicit one");
        check(req.set_feature_enabled("test.ram", "big-ram", false, &error),
              error.c_str());

        /* Unmet requirements fail loudly -- never "run the 8 MB build on
         * 2 MB". Package absent (removed, or a title excluded the builtin): */
        std::error_code rm_ec;
        fs::remove_all(req_root / "bundled/test.ram", rm_ec);
        {
            ModPackageManager missing(req_root);
            check(missing.scan(&error), error.c_str());
            check(missing.load_state(&error), error.c_str());
            check(missing.set_feature_enabled("test.mode", "mode", true, &error),
                  error.c_str());
            check(missing.set_feature_option("test.mode", "mode", "extras",
                                             "full", &error),
                  error.c_str());
            const ModResolution plan = missing.resolve("SLUS-TEST");
            check(!plan.ok && plan.plugins.empty() && plan.ordered.empty(),
                  "a requirement on an absent package must reject the plan");
            check(has_error(plan,
                            "test.mode/mode requires test.ram/big-ram, but "
                            "package test.ram is not in this build's mod "
                            "catalog"),
                  "the error must name the requiring feature and the "
                  "missing package");
            check(std::any_of(
                      plan.diagnostics.begin(), plan.diagnostics.end(),
                      [](const ModResolution::Diagnostic& d) {
                          return d.package_id == "test.mode" &&
                                 d.feature_id == "mode" &&
                                 d.other_package_id == "test.ram" &&
                                 d.other_feature_id == "big-ram";
                      }),
                  "the launcher must be able to mark the requiring feature row");
            check(missing.set_feature_option("test.mode", "mode", "extras",
                                             "none", &error),
                  error.c_str());
            check(missing.resolve("SLUS-TEST").ok,
                  "with the condition false an absent provider is irrelevant");
        }
        /* Version outside the declared range: */
        write_text(req_root / "bundled/test.ram/1.2.0/manifest.toml", provider);
        write_text(req_root / "bundled/test.mode/1.0.0/manifest.toml",
                   std::string(requiring("")).replace(
                       requiring("").find("requires_feature = \"big-ram\"\n"
                                          "when = { extras = \"full\" }"),
                       std::string("requires_feature = \"big-ram\"\n").size(),
                       "requires_feature = \"big-ram\"\nversion = \">=2.0.0\"\n"));
        {
            ModPackageManager versioned(req_root);
            check(versioned.scan(&error), error.c_str());
            check(versioned.scan_errors().empty(),
                  "a versioned requirement must parse");
            check(versioned.load_state(&error), error.c_str());
            check(versioned.set_feature_option("test.mode", "mode", "extras",
                                               "full", &error),
                  error.c_str());
            const ModResolution plan = versioned.resolve("SLUS-TEST");
            check(!plan.ok &&
                      has_error(plan, "test.ram 1.2.0 does not satisfy >=2.0.0"),
                  "a provider outside the version range must reject the plan");
        }
        /* Provider present but without the named feature: */
        write_text(req_root / "bundled/test.mode/1.0.0/manifest.toml",
                   requiring(""));
        write_text(req_root / "bundled/test.ram/1.2.0/manifest.toml",
                   "format_version = 6\n"
                   "id = \"test.ram\"\n"
                   "version = \"1.2.0\"\n"
                   "name = \"Big RAM\"\n"
                   "[[target]]\n"
                   "game_id = \"*\"\n"
                   "[[feature]]\n"
                   "id = \"big-ram\"\n"
                   "name = \"Big RAM\"\n"
                   "hidden = true\n"
                   "channel = \"developer\"\n"
                   "[[feature]]\n"
                   "id = \"other\"\n"
                   "name = \"Other\"\n");
        {
            /* A release build strips the developer feature, so the provider
             * has no big-ram: the requirement is unmet, not silently dropped. */
            ModPackageManager stripped(req_root);
            stripped.set_developer_channel_visible(false);
            check(stripped.scan(&error), error.c_str());
            check(stripped.load_state(&error), error.c_str());
            check(stripped.set_feature_option("test.mode", "mode", "extras",
                                              "full", &error),
                  error.c_str());
            const ModResolution plan = stripped.resolve("SLUS-TEST");
            check(!plan.ok &&
                      has_error(plan, "test.ram 1.2.0 has no feature big-ram"),
                  "a provider lacking the required feature must reject the plan");
        }

        /* Fixed point: a derived feature's own requirements, and its
         * in-package requires_feature constraints, are derived too. */
        write_text(req_root / "bundled/test.ram/1.2.0/manifest.toml",
                   "format_version = 7\n"
                   "id = \"test.ram\"\n"
                   "version = \"1.2.0\"\n"
                   "name = \"Big RAM\"\n"
                   "[[target]]\n"
                   "game_id = \"*\"\n"
                   "[[feature]]\n"
                   "id = \"big-ram\"\n"
                   "name = \"Big RAM\"\n"
                   "hidden = true\n"
                   "[[feature]]\n"
                   "id = \"map\"\n"
                   "name = \"Map\"\n"
                   "hidden = true\n"
                   "[[constraint]]\n"
                   "feature = \"big-ram\"\n"
                   "kind = \"requires_feature\"\n"
                   "requires_feature = \"map\"\n"
                   "[[requirement]]\n"
                   "feature = \"big-ram\"\n"
                   "package = \"test.bus\"\n"
                   "requires_feature = \"wide\"\n");
        write_text(req_root / "bundled/test.bus/1.0.0/manifest.toml",
                   "format_version = 5\n"
                   "id = \"test.bus\"\n"
                   "version = \"1.0.0\"\n"
                   "name = \"Bus\"\n"
                   "[[target]]\n"
                   "game_id = \"*\"\n"
                   "[[feature]]\n"
                   "id = \"wide\"\n"
                   "name = \"Wide\"\n"
                   "hidden = true\n");
        {
            ModPackageManager chain(req_root);
            check(chain.scan(&error), error.c_str());
            check(chain.scan_errors().empty(), "chained manifests must parse");
            check(chain.load_state(&error), error.c_str());
            check(chain.set_feature_option("test.mode", "mode", "extras",
                                           "full", &error),
                  error.c_str());
            const ModResolution plan = chain.resolve("SLUS-TEST");
            check(plan.ok, "a chained requirement must resolve");
            check(plan.implicit_features.size() == 2 &&
                      plan.implicit_features[0].package_id == "test.ram" &&
                      plan.implicit_features[1].package_id == "test.bus" &&
                      plan.implicit_features[1].required_by_package_id ==
                          "test.ram",
                  "a derived feature's own requirement must be derived too");
            const auto ram_sel = plan.selections.find("test.ram");
            check(ram_sel != plan.selections.end() &&
                      ram_sel->second.features.count("map") == 1 &&
                      ram_sel->second.features.at("map").enabled,
                  "a derived feature's in-package requires_feature must hold "
                  "in the plan's selection");
            check(!chain.feature_enabled("test.ram", "map") &&
                      !chain.feature_enabled("test.bus", "wide"),
                  "chained derivations must not leak into the player's state");

            /* A package another feature requires is in use: not removable. */
            fs::create_directories(req_root / "installed");
            fs::rename(req_root / "bundled/test.bus",
                       req_root / "installed/test.bus");
            ModPackageManager in_use(req_root);
            check(in_use.scan(&error), error.c_str());
            check(in_use.load_state(&error), error.c_str());
            check(in_use.set_feature_option("test.mode", "mode", "extras",
                                            "full", &error),
                  error.c_str());
            std::string remove_error;
            check(!in_use.remove_version("test.bus", "1.0.0", &remove_error) &&
                      remove_error.find("required by test.ram/big-ram") !=
                          std::string::npos,
                  "a version an active requirement needs must not be removable");
            check(in_use.set_feature_option("test.mode", "mode", "extras",
                                            "none", &error),
                  error.c_str());
            check(in_use.remove_version("test.bus", "1.0.0", &remove_error),
                  remove_error.c_str());
        }

        /* Schema: version-gated, owned, closed. */
        const auto rejects = [&](const std::string& name,
                                 const std::string& text, const char* why) {
            ModPackage parsed;
            std::string parse_error;
            write_text(req_root / name, text);
            check(!ModPackageManager::read_manifest(req_root / name, parsed,
                                                    &parse_error),
                  why);
        };
        std::string v6 = requiring("");
        v6.replace(0, std::string("format_version = 7").size(),
                   "format_version = 6");
        rejects("v6.toml", v6, "[[requirement]] must require format_version 7");
        rejects("self.toml",
                requiring("[[requirement]]\nfeature = \"mode\"\n"
                          "package = \"test.mode\"\n"
                          "requires_feature = \"mode\"\n"),
                "a requirement naming its own package must be rejected");
        rejects("unknown-field.toml",
                requiring("[[requirement]]\nfeature = \"mode\"\n"
                          "package = \"test.ram\"\n"
                          "requires_feature = \"big-ram\"\n"
                          "enabled = true\n"),
                "a requirement with an unknown field must be rejected");
        rejects("unknown-owner.toml",
                requiring("[[requirement]]\nfeature = \"nope\"\n"
                          "package = \"test.ram\"\n"
                          "requires_feature = \"big-ram\"\n"),
                "a requirement owned by an unknown feature must be rejected");
        rejects("bad-when.toml",
                requiring("[[requirement]]\nfeature = \"mode\"\n"
                          "package = \"test.ram\"\n"
                          "requires_feature = \"big-ram\"\n"
                          "when = { extras = \"ludicrous\" }\n"),
                "a requirement condition must name a declared choice");
        mod_clear_plugins_for_tests();
    }

    {
        const auto media_root = root / "media-catalog";
        const auto manifest_path = media_root / "packages/media.mod/1.0.0/manifest.toml";
        std::vector<uint8_t> rom(64);
        rom[0] = 0x80; rom[1] = 0x37; rom[2] = 0x12; rom[3] = 0x40;
        const auto owner = media_root / "owner.z64";
        const auto moved = media_root / "moved.v64";
        write_bytes(owner, rom);
        const std::string declaration =
            "id = \"media.mod\"\nversion = \"1.0.0\"\nname = \"Media\"\n"
            "[[target]]\ngame_id = \"SLUS-TEST\"\n"
            "[[feature]]\nid = \"arena\"\nname = \"Arena\"\n"
            "[[resource]]\nfeature = \"arena\"\nid = \"rom\"\nlabel = \"ROM\"\n"
            "format = \"n64-rom\"\nrequired = true\nsize = 64\nsha256 = \"" + sha256_hex(rom) + "\"\n";
        write_text(manifest_path, "format_version = 8\n" + declaration);
        ModPackageManager media(media_root);
        check(media.scan(&error) && media.scan_errors().empty(), "verified-media manifest parses");
        const auto stock_plan = media.resolve("SLUS-TEST");
        check(stock_plan.ok && stock_plan.resources.empty(), "disabled donor mod needs no media");
        check(media.set_feature_enabled("media.mod", "arena", true, &error), error.c_str());
        check(!media.resolve("SLUS-TEST").ok, "enabled donor mod without media cannot launch");
        check(media.set_feature_resource_path("media.mod", "arena", "rom", owner, &error), error.c_str());
        auto pinned = media.resolve("SLUS-TEST");
        check(pinned.ok && pinned.resources.size() == 1 && pinned.resources[0].bytes &&
              *pinned.resources[0].bytes == rom, "plan contains verified canonical bytes");
        auto swapped = rom;
        for (size_t i = 0; i < swapped.size(); i += 2) std::swap(swapped[i], swapped[i + 1]);
        write_bytes(moved, swapped);
        check(media.set_feature_resource_path("media.mod", "arena", "rom", moved, &error), error.c_str());
        check(media.resolve("SLUS-TEST").fingerprint == pinned.fingerprint,
              "donor fingerprint depends on canonical identity rather than path or byte order");
        swapped[24] ^= 1;
        write_bytes(moved, swapped);
        check(!media.resolve("SLUS-TEST").ok, "wrong same-size media blocks plan");
        fs::remove(moved);
        check(!media.resolve("SLUS-TEST").ok, "removed media blocks a new plan");
        check(media.set_feature_enabled("media.mod", "arena", false, &error), error.c_str());
        const auto restored = media.resolve("SLUS-TEST");
        check(restored.ok && restored.resources.empty() && restored.fingerprint == stock_plan.fingerprint,
              "disabling donor mod restores the exact stock plan");
        write_text(manifest_path, "format_version = 7\n" + declaration);
        ModPackage invalid;
        check(!ModPackageManager::read_manifest(manifest_path, invalid, &error),
              "old manifest version cannot silently ignore donor verification");
        auto negative_size = declaration;
        negative_size.replace(negative_size.find("size = 64"), 9, "size = -1");
        write_text(manifest_path, "format_version = 8\n" + negative_size);
        check(!ModPackageManager::read_manifest(manifest_path, invalid, &error), "negative media size rejected");
    }

    {
        const auto folder = root / "shared-preparation";
        const auto source = folder / "source.iso", replacement = folder / "replacement.iso";
        const auto asset = folder / "cache/asset.dat";
        const std::vector<uint8_t> data{1,2,3,4};
        write_bytes(source, data);write_bytes(replacement, data);write_bytes(asset, data);
        for(const char* id : {"cars", "music"}) {
            std::string manifest = "format_version = 9\nid = \"" + std::string(id) +
                "\"\nversion = \"1.0.0\"\nname = \"Import\"\nprepare = \"test.media\"\n"
                "[[target]]\ngame_id = \"SLUS-TEST\"\n"
                "[[feature]]\nid = \"content\"\nname = \"Content\"\n"
                "[[resource]]\nfeature = \"content\"\nid = \"source\"\nlabel = \"Disc\"\n"
                "input_only = true\nshared_source = \"game.original\"\nrequired = true\n"
                "[[resource]]\nfeature = \"content\"\nid = \"asset\"\nlabel = \"Asset\"\n"
                "hidden = true\nrequired = true\nsize = 4\nsha256 = \"" + sha256_hex(data) + "\"\n";
            write_text(folder / "bundled" / id / "1.0.0/manifest.toml", manifest);
        }
        ModPackageManager manager(folder);
        check(manager.scan(&error) && manager.scan_errors().empty(), "source/preparation catalog parses");
        check(!manager.set_generated_feature_resource_default("cars", "content", "source", "generated/source", &error),
              "generated defaults cannot appoint shared user sources");
        check(manager.set_feature_resource_path("cars", "content", "source", source, &error), error.c_str());
        check(manager.feature_resource_path("music", "content", "source") == source, "source picker prefills sibling package");
        check(manager.set_feature_resource_path("music", "content", "source", replacement, &error), error.c_str());
        check(manager.feature_resource_path("cars", "content", "source") == replacement, "source sharing works in both directions");
        check(manager.save_state(&error), error.c_str());
        ModPackageManager reload(folder);check(reload.scan(&error) && reload.load_state(&error), error.c_str());
        check(reload.feature_resource_path("cars", "content", "source") == replacement, "shared binding survives restart");
        int calls = 0;bool fail = false;
        check(mod_register_media_preparer("test.media",[&](const ModPrepareContext& context,
            std::map<std::string,fs::path>& output,std::string& reason){
            ++calls;
            check(context.disc_path == source, "preparer inherits main disc picker");
            check(context.inputs.at("source") == replacement, "preparer receives shared source");
            if(fail){reason="invalid input";return false;}
            output["asset"] = asset;return true;
        }), "trusted preparer registered");
        check(reload.prepare_resources("SLUS-TEST", source, folder/"cache", &error) && calls==0, "disabled imports do not prepare media");
        check(reload.set_feature_enabled("cars", "content", true, &error), error.c_str());
        check(reload.resolve("SLUS-TEST", {}, {}, true).ok,
              "launcher preview does not request generated asset paths");
        check(!reload.resolve("SLUS-TEST").ok,
              "runtime still rejects content before preparation");
        check(reload.prepare_resources("SLUS-TEST", source, folder/"cache", &error), error.c_str());
        auto prepared = reload.resolve("SLUS-TEST");
        check(prepared.ok && prepared.resources.size()==1 && prepared.resources[0].id=="asset", "only derived assets enter runtime plan");
        const auto before = reload.feature_resource_path("cars", "content", "asset");
        int progress_calls=0;
        check(!reload.prepare_resources("SLUS-TEST",source,folder/"cache",&error,false,
            [&](float,const std::string&){return ++progress_calls<2;}),"cancel after provider prevents selection publication");
        check(reload.feature_resource_path("cars","content","asset")==before,"cancel retains prior derived binding");
        fail=true;check(!reload.prepare_resources("SLUS-TEST", source, folder/"cache", &error), "failed preparation refuses launch");
        check(reload.feature_resource_path("cars", "content", "asset")==before, "failed preparation preserves prior bindings");
        write_bytes(asset, {4,3,2,1});check(!reload.resolve("SLUS-TEST").ok, "corrupt derived output fails engine verification");
    }

    /* Format 9 + 14: a preparer may fill a contents-identity folder of its own
     * feature. The context names where each such folder resolves now; the
     * output must be that folder, and the plan hashes it like any contents
     * resource. With the feature off the folder never reaches either
     * fingerprint. */
    {
        const auto folder = root / "prepared-folder";
        const std::string head_text =
            "format_version = 14\nid = \"gen.mod\"\nversion = \"1.0.0\"\nname = \"Generated\"\n"
            "prepare = \"test.folder\"\n[[target]]\ngame_id = \"SLUS-TEST\"\n"
            "[[feature]]\nid = \"base\"\nname = \"Base\"\ndefault_enabled = true\n"
            "[[feature]]\nid = \"gen\"\nname = \"Gen\"\n";
        const std::string out_resource =
            "[[resource]]\nfeature = \"gen\"\nid = \"out\"\nlabel = \"Out\"\nformat = \"directory\"\n"
            "hidden = true\nrequired = true\ndefault = \"generated/gen\"\ndefault_root = \"mods\"\n";
        const fs::path manifest = folder / "bundled/gen.mod/1.0.0/manifest.toml";
        const fs::path generated = fs::absolute(folder / "generated/gen");
        int mode = 0, calls = 0;
        std::map<std::string, fs::path> seen;
        check(mod_register_media_preparer("test.folder", [&](const ModPrepareContext& context,
            std::map<std::string, fs::path>& output, std::string&) {
            if (context.feature_id != "gen") return true;  /* "base" prepares nothing */
            ++calls;
            seen = context.folders;
            const auto found = context.folders.find("out");
            const fs::path out = found == context.folders.end() ? generated : found->second;
            write_bytes(out / "a.bin", {1, 2, 3});
            write_bytes(out / "b/c.bin", {4, 5});
            output["out"] = mode == 1 ? folder / "elsewhere" : out;
            return true;
        }), "folder preparer registered");
        const auto manager = [&](ModPackageManager& m, const fs::path& r) {
            m.set_root(r);
            std::string e;
            check(m.scan(&e) && m.scan_errors().empty() && m.load_state(&e), "generated package scans");
        };
        const auto out_of = [](const ModResolution& p) {
            const auto it = std::find_if(p.resources.begin(), p.resources.end(),
                [](const ModResolution::Resource& r) { return r.id == "out"; });
            return it == p.resources.end() ? nullptr : &*it;
        };

        /* disabled_feature_folder_not_fingerprinted: the baseline is the same
         * package with no folder resource at all and no folder on disk. */
        write_text(manifest, head_text);
        ModPackageManager plain;
        manager(plain, folder);
        const ModResolution baseline = plain.resolve("SLUS-TEST");
        check(baseline.ok && !baseline.fingerprint.empty(), "the package without the folder resolves");
        write_text(manifest, head_text + out_resource + "identity = \"contents\"\n");
        write_bytes(generated / "a.bin", {9});
        {
            ModPackageManager off;
            manager(off, folder);
            const ModResolution with_files = off.resolve("SLUS-TEST");
            check(with_files.ok && with_files.fingerprint == baseline.fingerprint &&
                      with_files.savestate_fingerprint == baseline.savestate_fingerprint,
                  "a disabled feature's folder with files leaves both fingerprints as without it");
            write_bytes(generated / "a.bin", {8, 7});
            const ModResolution changed = off.resolve("SLUS-TEST");
            check(changed.ok && changed.fingerprint == baseline.fingerprint &&
                      changed.savestate_fingerprint == baseline.savestate_fingerprint,
                  "changing a disabled feature's folder changes neither fingerprint");
        }
        fs::remove_all(generated, ec);

        /* prepared_folder_output */
        ModPackageManager on;
        manager(on, folder);
        check(on.set_feature_enabled("gen.mod", "gen", true, &error), error.c_str());
        check(on.prepare_resources("SLUS-TEST", {}, folder / "cache", &error), error.c_str());
        check(calls == 1 && seen.size() == 1 && seen.count("out") && seen.at("out") == generated,
              "the context names the feature's contents folder, mods root applied");
        check(on.feature_resource_path("gen.mod", "gen", "out") == generated,
              "the binding becomes the prepared folder");
        const std::string a_entry = std::string("a.bin") + '\0' + "3\n" + "\x01\x02\x03";
        const std::string c_entry = std::string("b/c.bin") + '\0' + "2\n" + "\x04\x05";
        const std::string formula = a_entry + c_entry;
        const ModResolution prepared = on.resolve("SLUS-TEST");
        check(prepared.ok && out_of(prepared) && out_of(prepared)->content_identity &&
                  out_of(prepared)->sha256 == sha256_hex(std::vector<uint8_t>(formula.begin(), formula.end())),
              "the prepared folder resolves and hashes as its contents");
        check(prepared.fingerprint != baseline.fingerprint, "the enabled folder enters the fingerprint");
        write_bytes(generated / "b/c.bin", {4, 6});
        const ModResolution edited = on.resolve("SLUS-TEST");
        check(edited.ok && edited.fingerprint != prepared.fingerprint,
              "changing a prepared file changes the fingerprint");
        /* A prepared folder at its default is not persisted: state.toml holds
         * no path for it, so a copied state.toml or a moved install cannot point
         * the plan, or the next preparer, at another install's folder. */
        const auto read_state = [](const fs::path& r) {
            std::ifstream in(r / "state.toml", std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        check(on.save_state(&error), error.c_str());
        const std::string prepared_state = read_state(folder);
        check(prepared_state.find("[feature.resources]") == std::string::npos &&
                  prepared_state.find("generated") == std::string::npos,
              "a prepared folder at its default is not saved in state.toml");
        check(edited.ok && out_of(edited) && out_of(edited)->path == generated,
              "the plan still binds the default folder");
        {
            const fs::path other = root / "prepared-folder-copy";
            const fs::path other_generated = fs::absolute(other / "generated/gen");
            write_text(other / "bundled/gen.mod/1.0.0/manifest.toml",
                       head_text + out_resource + "identity = \"contents\"\n");
            fs::copy_file(folder / "state.toml", other / "state.toml", ec);
            ModPackageManager copied;
            manager(copied, other);
            calls = 0;
            check(copied.prepare_resources("SLUS-TEST", {}, other / "cache", &error) && calls == 1 &&
                      seen.count("out") && seen.at("out") == other_generated &&
                      fs::exists(other_generated / "a.bin"),
                  "a state.toml copied from another install prepares into this install's folder");
            const ModResolution copied_plan = copied.resolve("SLUS-TEST");
            check(copied_plan.ok && out_of(copied_plan) && out_of(copied_plan)->path == other_generated,
                  "a state.toml copied from another install binds this install's folder");
        }
        /* Off again after preparing: still not part of
         * either fingerprint, whatever the folder holds. */
        check(on.set_feature_enabled("gen.mod", "gen", false, &error), error.c_str());
        write_bytes(generated / "a.bin", {0});
        const ModResolution off_again = on.resolve("SLUS-TEST");
        check(off_again.ok && off_again.fingerprint == baseline.fingerprint &&
                  off_again.savestate_fingerprint == baseline.savestate_fingerprint,
              "turned off after preparing, the folder leaves both fingerprints");
        /* Prepared, then off, then saved: the state file equals one that was
         * never prepared, byte for byte. */
        check(on.save_state(&error), error.c_str());
        {
            const fs::path never_root = root / "prepared-folder-never";
            write_text(never_root / "bundled/gen.mod/1.0.0/manifest.toml",
                       head_text + out_resource + "identity = \"contents\"\n");
            ModPackageManager never;
            manager(never, never_root);
            check(never.set_feature_enabled("gen.mod", "gen", true, &error) &&
                      never.set_feature_enabled("gen.mod", "gen", false, &error) && never.save_state(&error),
                  error.c_str());
            check(read_state(folder) == read_state(never_root) && !read_state(folder).empty(),
                  "prepared then turned off, state.toml equals the never-prepared one");
        }

        /* prepared_folder_wrong_path_refused */
        check(on.set_feature_enabled("gen.mod", "gen", true, &error), error.c_str());
        mode = 1;
        calls = 0;
        check(!on.prepare_resources("SLUS-TEST", {}, folder / "cache", &error) && calls == 1 &&
                  error.find("preparer output for out is not its folder") != std::string::npos,
              "an output outside the feature's folder is refused");
        mode = 0;

        /* folder_output_needs_contents_identity */
        write_text(manifest, head_text + out_resource);
        ModPackageManager by_path;
        manager(by_path, folder);
        check(by_path.set_feature_enabled("gen.mod", "gen", true, &error), error.c_str());
        calls = 0;
        check(!by_path.prepare_resources("SLUS-TEST", {}, folder / "cache", &error) && calls == 1 &&
                  seen.empty() &&
                  error.find("preparer returned an undeclared or unverified output") != std::string::npos,
              "a path-identity folder output is still refused");
    }

    {
        const auto folder=root/"resource-overlays";
        const auto asset=folder/"local"/"derived.dat";
        const auto manifest_path=folder/"bundled/prepared.overlay/1.0.0/manifest.toml";
        const std::vector<uint8_t> bytes={1,2,3,4,5,6};
        const std::vector<uint8_t> slice={3,4,5};
        const std::string disc_hash(64,'a');
        auto make_manifest=[&](const std::string& source_fields,const std::string& feature="active") {
            return "format_version = 10\nid = \"prepared.overlay\"\nversion = \"1.0.0\"\nname = \"Prepared overlay\"\nprepare = \"test.overlay\"\n"
                "[[target]]\ngame_id = \"SLUS-TEST\"\ndisc_sha256 = \""+disc_hash+"\"\n"
                "[[feature]]\nid = \"active\"\nname = \"Active\"\ndefault_enabled = true\n"
                "[[feature]]\nid = \"other\"\nname = \"Other\"\n"
                "[[resource]]\nfeature = \""+feature+"\"\nid = \"asset\"\nlabel = \"Derived asset\"\nformat = \"file\"\nrequired = true\nhidden = true\nsize = 6\nsha256 = \""+sha256_hex(bytes)+"\"\n"
                "[[overlay]]\nfeature = \"active\"\ntarget = \"disc_raw\"\noffset = 2340\n"+source_fields+
                "sha256 = \""+sha256_hex(slice)+"\"\nexpected_sha256 = \""+sha256_hex({0,0,0})+"\"\n";
        };
        const std::string fields="resource = \"asset\"\nresource_offset = 2\nsize = 3\n";
        write_text(manifest_path,make_manifest(fields));
        ModPackageManager manager(folder);
        check(manager.scan(&error) && manager.scan_errors().empty(),"resource overlay scans before generated file exists");
        check(manager.resolve("SLUS-TEST",{},disc_hash,true).ok,"preview defers prepared resource overlay");
        check(!manager.resolve("SLUS-TEST",{},disc_hash).ok,"runtime refuses missing overlay source");
        write_bytes(asset,bytes);
        check(manager.set_feature_resource_path("prepared.overlay","active","asset",asset,&error),error.c_str());
        const auto plan=manager.resolve("SLUS-TEST",{},disc_hash);
        check(plan.ok && plan.overlays.size()==1 && plan.resources.size()==1,"verified resource overlay resolves");
        if(plan.overlays.size()==1) {
            check(plan.overlays[0].payload==slice && plan.overlays[0].location==2340,"overlay selects exact declared slice and target offset");
        }
        write_bytes(asset,{1,2,3,4,5,7});
        check(!manager.resolve("SLUS-TEST",{},disc_hash).ok,"mutated resource rejected even when selected slice did not change");
        write_text(manifest_path,make_manifest("resource = \"asset\"\nresource_offset = 4\nsize = 3\n"));
        ModPackageManager bounds(folder);bounds.scan(&error);
        check(!bounds.scan_errors().empty(),"resource slice beyond declared extent rejected");
        write_text(manifest_path,make_manifest(fields+"file = \"payload.dat\"\n"));
        ModPackageManager both(folder);both.scan(&error);
        check(!both.scan_errors().empty(),"ambiguous file and resource sources rejected");
        write_text(manifest_path,make_manifest(fields,"other"));
        ModPackageManager ownership(folder);ownership.scan(&error);
        check(!ownership.scan_errors().empty(),"cross-feature overlay source rejected");
        write_text(manifest_path,make_manifest("resource = \"asset\"\nresource_offset = -1\nsize = 3\n"));
        ModPackageManager negative(folder);negative.scan(&error);
        check(!negative.scan_errors().empty(),"negative resource slice rejected");
    }
    {
        /* [[plugin]] netplay = "host_only" (format 11): a feature made only of
         * such plugins changes nothing the guest executes, so it is left out
         * of the plan fingerprint (two peers that differ only in, say, the CRT
         * Filter run the same game), and it may own nothing else. A feature
         * may also declare vsync = "off" for the launcher's VSync row. */
        const fs::path folder = root / "host-only";
        mod_clear_plugins_for_tests();
        check(mod_register_activation_plugin("test.look", +[]() {}),
              "host-only test plugin must register");
        check(mod_register_activation_plugin("test.sim", +[]() {}),
              "simulation test plugin must register");
        const auto head = [](const std::string& id, int format) {
            return "format_version = " + std::to_string(format) + "\nid = \"" + id +
                   "\"\nversion = \"1.0.0\"\nname = \"" + id +
                   "\"\nresolver = \"declarative\"\n[[target]]\ngame_id = \"*\"\n";
        };
        write_text(folder / "packages/look.mod/1.0.0/manifest.toml",
            head("look.mod", 11) +
            "[[feature]]\nid = \"look\"\nname = \"Look\"\n"
            "[[option]]\nfeature = \"look\"\nid = \"tone\"\nlabel = \"Tone\"\n"
            "type = \"choice\"\ndefault = \"a\"\n"
            "[[option.choice]]\nvalue = \"a\"\nlabel = \"A\"\n"
            "[[option.choice]]\nvalue = \"b\"\nlabel = \"B\"\n"
            "[[plugin]]\nfeature = \"look\"\nid = \"test.look\"\nnetplay = \"host_only\"\n");
        write_text(folder / "packages/sim.mod/1.0.0/manifest.toml",
            head("sim.mod", 11) +
            "[[feature]]\nid = \"sim\"\nname = \"Sim\"\nvsync = \"off\"\n"
            "[[plugin]]\nfeature = \"sim\"\nid = \"test.sim\"\n");
        ModPackageManager host(folder);
        check(host.scan(&error) && host.scan_errors().empty(), "host-only catalog scans");
        check(host.load_state(&error), error.c_str());
        const ModPackage& look = host.packages().at("look.mod").at("1.0.0");
        const ModPackage& sim = host.packages().at("sim.mod").at("1.0.0");
        check(look.features.size() == 1 && look.features[0].host_only &&
                  !look.features[0].vsync_off,
              "a feature made only of host_only plugins is host-only");
        check(sim.features.size() == 1 && !sim.features[0].host_only &&
                  sim.features[0].vsync_off,
              "vsync = \"off\" is read; an ordinary plugin's feature is not host-only");
        check(host.set_feature_enabled("sim.mod", "sim", true, &error), error.c_str());
        const ModResolution base = host.resolve("SLUS-TEST");
        check(base.ok, "simulation-only plan resolves");
        check(host.set_feature_enabled("look.mod", "look", true, &error), error.c_str());
        const ModResolution with_look = host.resolve("SLUS-TEST");
        check(with_look.ok && with_look.plugins.size() == 2,
              "the host-only feature still activates its plugin");
        bool host_only_flag = false;
        for (const auto& plugin : with_look.plugins)
            if (plugin.id == "test.look") host_only_flag = plugin.netplay_host_only;
        check(host_only_flag, "the resolved plugin carries netplay_host_only");
        check(with_look.fingerprint == base.fingerprint,
              "enabling a host-only feature must not change the plan fingerprint");
        check(host.set_feature_option("look.mod", "look", "tone", "b", &error), error.c_str());
        check(host.resolve("SLUS-TEST").fingerprint == base.fingerprint,
              "a host-only feature's options must not change the plan fingerprint");
        /* A host-only feature may declare a resource (an HD texture pack
         * folder): it feeds only the host plugin, so it is resolved and
         * flagged but never enters the fingerprint, whatever folder is
         * chosen. Isolated save states and netplay checks need no identity
         * for it (mod_runtime netplay_resources_verified). */
        write_text(folder / "packages/pack.mod/1.0.0/manifest.toml",
            head("pack.mod", 11) +
            "[[feature]]\nid = \"pack\"\nname = \"Pack\"\n"
            "[[resource]]\nfeature = \"pack\"\nid = \"dir\"\nlabel = \"Dir\"\n"
            "format = \"directory\"\nrequired = true\n"
            "[[plugin]]\nfeature = \"pack\"\nid = \"test.look\"\nnetplay = \"host_only\"\n");
        fs::create_directories(folder / "pack-a", ec);
        fs::create_directories(folder / "pack-b", ec);
        ModPackageManager packs(folder);
        check(packs.scan(&error) && packs.scan_errors().empty(),
              "a host-only feature may declare a resource");
        check(packs.load_state(&error), error.c_str());
        check(packs.packages().at("pack.mod").at("1.0.0").features[0].host_only,
              "a host-only feature with a resource stays host-only");
        check(packs.set_feature_enabled("sim.mod", "sim", true, &error), error.c_str());
        const ModResolution pack_base = packs.resolve("SLUS-TEST");
        check(packs.set_feature_enabled("pack.mod", "pack", true, &error), error.c_str());
        check(packs.set_feature_resource_path("pack.mod", "pack", "dir", folder / "pack-a", &error),
              error.c_str());
        const ModResolution pack_a = packs.resolve("SLUS-TEST");
        check(pack_a.ok && pack_a.resources.size() == 1 && pack_a.resources[0].host_only &&
                  !pack_a.resources[0].bytes,
              "the host-only resource resolves as an unhashed, host-only folder");
        check(pack_a.fingerprint == pack_base.fingerprint,
              "a host-only resource must not change the plan fingerprint");
        check(packs.set_feature_resource_path("pack.mod", "pack", "dir", folder / "pack-b", &error),
              error.c_str());
        check(packs.resolve("SLUS-TEST").fingerprint == pack_base.fingerprint,
              "choosing another host-only folder must not change the plan fingerprint");
        fs::remove_all(folder / "packages/pack.mod", ec);

        check(host.set_feature_enabled("sim.mod", "sim", false, &error), error.c_str());
        check(host.resolve("SLUS-TEST").fingerprint != base.fingerprint,
              "an ordinary plugin feature still changes the fingerprint");

        const auto rejects = [&](const std::string& body, const char* what) {
            const fs::path bad = root / "host-only-bad";
            fs::remove_all(bad, ec);
            write_text(bad / "packages/bad.mod/1.0.0/manifest.toml", body);
            ModPackageManager probe(bad);
            (void)probe.scan(&error);
            check(!probe.scan_errors().empty(), what);
            fs::remove_all(bad, ec);
        };
        rejects(head("bad.mod", 10) +
                "[[feature]]\nid = \"f\"\nname = \"F\"\n"
                "[[plugin]]\nfeature = \"f\"\nid = \"test.look\"\nnetplay = \"host_only\"\n",
                "netplay = \"host_only\" requires format_version 11");
        rejects(head("bad.mod", 10) + "[[feature]]\nid = \"f\"\nname = \"F\"\nvsync = \"off\"\n",
                "feature vsync requires format_version 11");
        rejects(head("bad.mod", 11) + "[[feature]]\nid = \"f\"\nname = \"F\"\nvsync = \"on\"\n",
                "feature vsync accepts only \"off\"");
        rejects(head("bad.mod", 11) +
                "[[feature]]\nid = \"f\"\nname = \"F\"\n"
                "[[plugin]]\nfeature = \"f\"\nid = \"test.look\"\nnetplay = \"host_only\"\n"
                "[[plugin]]\nfeature = \"f\"\nid = \"test.sim\"\n",
                "a host_only feature may not also carry an ordinary plugin");
        rejects(head("bad.mod", 11) +
                "[[feature]]\nid = \"f\"\nname = \"F\"\n"
                "[[plugin]]\nfeature = \"f\"\nid = \"test.look\"\nnetplay = \"host_only\"\n"
                "[[patch]]\nfeature = \"f\"\ntarget = \"main_exe\"\naddress = 2147487744\n"
                "expected = \"01 02 03 04\"\nreplace = \"05 06 07 08\"\n",
                "a host_only feature may not patch the game");
        mod_clear_plugins_for_tests();
    }
    fs::remove_all(root, ec);
    if (failures) {
        std::cerr << failures << " mod package test(s) failed\n";
        return 1;
    }
    std::cout << "mod package tests passed\n";
    return 0;
}
