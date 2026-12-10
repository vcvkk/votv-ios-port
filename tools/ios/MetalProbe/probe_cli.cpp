// Desktop check of probe_core on the player's own pak (macOS or Linux), the same code the iOS app runs.
//
//   probe_cli <VotV-WindowsNoEditor.pak> [out_dir]
//   probe_cli --textures <VotV-WindowsNoEditor.pak>   (pixel formats named by cooked texture packages)
//
// Prints counts per archive and stage. With out_dir it also writes <n>_<stage>_<hash>.metal files named
// like tools/shaders/shader_archive.py does, so the output can be diffed against the Python tools or fed
// to tools/shaders/metal_compile_check.py. BYOA: those files are game content, keep them local.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "probe_core.h"

// Counts the PF_* pixel-format names in each package that mentions Texture2D. A rough census for the
// texture plan (docs/ios/TEXTURES-iOS.md), not a parser: it prints names only, never texture data.
static int texture_census(const votv::Pak& pak) {
    std::map<std::string, int> fmt;
    int packages = 0;
    for (const std::string& p : pak.paths_ending_with(".uasset")) {
        auto b = pak.read_file(p);
        std::string s(b.begin(), b.end());
        if (s.find("Texture2D") == std::string::npos) continue;
        bool any = false;
        for (size_t i = s.find("PF_"); i != std::string::npos; i = s.find("PF_", i + 3)) {
            size_t j = i + 3;
            while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
            std::string name = s.substr(i, j - i);
            if (name.find("_GEN_VARIABLE") != std::string::npos) continue;  // material parameter, not a format
            fmt[name]++;
            any = true;
        }
        packages += any;
    }
    uint64_t bulk = 0;
    for (const std::string& p : pak.paths_ending_with(".ubulk")) bulk += pak.read_file(p).size();
    std::printf("texture packages: %d, .ubulk total: %.2f GB\n", packages, bulk / 1e9);
    for (const auto& [name, n] : fmt) std::printf("  %-20s %d\n", name.c_str(), n);
    return 0;
}

int main(int argc, char** argv) {
    bool textures = argc > 1 && std::string(argv[1]) == "--textures";
    if (textures) { ++argv; --argc; }
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s [--textures] <pak> [out_dir]\n", argv[0]);
        return 2;
    }
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) { std::perror("open"); return 1; }
    struct stat st;
    fstat(fd, &st);
    std::string out = argc > 2 ? argv[2] : "";
    try {
        votv::Pak pak([fd](uint64_t off, void* dst, size_t n) {
            size_t done = 0;
            while (done < n) {
                ssize_t k = pread(fd, static_cast<char*>(dst) + done, n - done, off_t(off + done));
                if (k <= 0) return false;
                done += size_t(k);
            }
            return true;
        }, uint64_t(st.st_size));
        std::printf("pak v%u, %zu files\n", pak.version(), pak.file_count());
        if (textures) return texture_census(pak);
        for (const std::string& path : pak.paths_ending_with("-SF_VULKAN_SM5.ushaderbytecode")) {
            auto data = pak.read_file(path);
            auto a = votv::parse_shader_archive(data);
            std::string sub = path.substr(path.find("ShaderArchive-") + 14);
            sub = sub.substr(0, sub.find('-'));
            if (!out.empty()) mkdir((out + "/" + sub).c_str(), 0755);
            std::map<std::string, int> ok, fail, ab;
            std::map<std::string, int> errors;
            int hdr_ok = 0, hdr_fail = 0, hdr_bad_binding = 0;
            for (size_t i = 0; i < a.shaders.size(); i++) {
                std::string st = votv::stage_name(votv::stage_of(a.shaders[i].frequency));
                auto code = votv::shader_code(data, a, i);
                auto spv = code.empty() ? std::vector<uint32_t>() : votv::find_spirv(code);
                if (spv.empty()) { fail[st]++; errors["no SPIR-V or bad compression"]++; continue; }
                try {
                    auto h = votv::parse_vulkan_header(code);
                    // Every bound SPIR-V info must point at the operand of OpDecorate <id> Binding.
                    auto check = [&](const votv::VkSpirvInfo& s) {
                        if (!s.bound()) return;
                        if (s.binding_word < 3 || s.binding_word >= spv.size() || (spv[s.binding_word - 3] & 0xffff) != 71 ||
                            spv[s.binding_word - 1] != 33)
                            hdr_bad_binding++;
                    };
                    for (auto& ub : h.uniform_buffers) check(ub.spirv);
                    for (auto& g : h.globals) check(g.spirv);
                    for (auto& pk : h.packed_ubs) check(pk.spirv);
                    hdr_ok++;
                } catch (const std::exception& e) {
                    hdr_fail++;
                    errors[std::string("header: ") + e.what()]++;
                }
                auto r = votv::spirv_to_msl(std::move(spv));
                if (!r.ok) { fail[st]++; errors[r.error.substr(0, 100)]++; continue; }
                ok[st]++;
                if (r.layout.argument_buffers) ab[st]++;
                if (!out.empty()) {
                    char name[64];
                    std::snprintf(name, sizeof name, "%05zu_%s_%.16s.metal", i, st.c_str(), a.shaders[i].hash_hex.c_str());
                    std::ofstream(out + "/" + sub + "/" + name) << r.msl;
                }
            }
            std::printf("%s: %zu shaders in %zu shader maps\n", sub.c_str(), a.shaders.size(), a.shader_map_count);
            std::printf("  Vulkan headers parsed %d, failed %d, bindings not on a Binding decoration %d\n", hdr_ok, hdr_fail,
                        hdr_bad_binding);
            for (auto& kv : ok) std::printf("  %s ok %d\n", kv.first.c_str(), kv.second);
            for (auto& kv : ab) std::printf("  %s with argument buffers %d\n", kv.first.c_str(), kv.second);
            for (auto& kv : fail) std::printf("  %s failed %d\n", kv.first.c_str(), kv.second);
            for (auto& kv : errors) std::printf("    %d x %s\n", kv.second, kv.first.c_str());
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
