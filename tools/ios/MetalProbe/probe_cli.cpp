// Desktop check of probe_core on the player's own pak (macOS or Linux), the same code the iOS app runs.
//
//   probe_cli <VotV-WindowsNoEditor.pak> [out_dir]
//
// Prints counts per archive and stage. With out_dir it also writes <n>_<stage>_<hash>.metal files named
// like tools/shaders/shader_archive.py does, so the output can be diffed against the Python tools or fed
// to tools/shaders/metal_compile_check.py. BYOA: those files are game content, keep them local.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "probe_core.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <pak> [out_dir]\n", argv[0]);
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
        for (const std::string& path : pak.paths_ending_with("-SF_VULKAN_SM5.ushaderbytecode")) {
            auto data = pak.read_file(path);
            auto a = votv::parse_shader_archive(data);
            std::string sub = path.substr(path.find("ShaderArchive-") + 14);
            sub = sub.substr(0, sub.find('-'));
            if (!out.empty()) mkdir((out + "/" + sub).c_str(), 0755);
            std::map<std::string, int> ok, fail, ab;
            std::map<std::string, int> errors;
            for (size_t i = 0; i < a.shaders.size(); i++) {
                std::string st = votv::stage_name(votv::stage_of(a.shaders[i].frequency));
                auto code = votv::shader_code(data, a, i);
                auto spv = code.empty() ? std::vector<uint32_t>() : votv::find_spirv(code);
                if (spv.empty()) { fail[st]++; errors["no SPIR-V or bad compression"]++; continue; }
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
