// See probe_core.h. Formats are documented in tools/shaders/shader_archive.py, tools/reverse/pak11.py
// and tools/shaders/metal_remap.py; this file follows them rule for rule.
#include "probe_core.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "lz4.h"
#include "spirv_msl.hpp"

namespace votv {
namespace {

constexpr uint32_t kPakMagic = 0x5A6F12E1;
constexpr size_t kPakFooter = 221;  // v11: guid 16, encrypted 1, magic 4, version 4, offset 8, size 8, sha1 20, 5 x 32 method names
constexpr size_t kPakDataHeader = 53;  // in-data FPakEntry of an uncompressed entry
constexpr uint32_t kSpirvMagic = 0x07230203;

struct Cursor {
    const uint8_t* p;
    size_t n;
    size_t o = 0;
    void need(size_t k) const {
        if (o + k > n) throw std::runtime_error("unexpected end of data");
    }
    template <class T> T get() {
        need(sizeof(T));
        T v;
        std::memcpy(&v, p + o, sizeof(T));
        o += sizeof(T);
        return v;
    }
    void skip(size_t k) { need(k); o += k; }
    std::string fstring() {
        int32_t len = get<int32_t>();
        if (len == 0) return {};
        if (len > 0) {
            need(size_t(len));
            std::string s(reinterpret_cast<const char*>(p + o), size_t(len) - 1);
            o += size_t(len);
            return s;
        }
        // UTF-16: pak paths are ASCII in practice; keep the low byte.
        size_t chars = size_t(-int64_t(len));
        need(chars * 2);
        std::string s;
        for (size_t i = 0; i + 1 < chars; i++) s.push_back(char(p[o + i * 2]));
        o += chars * 2;
        return s;
    }
};

std::vector<uint8_t> read_range(const ReadFn& read, uint64_t off, uint64_t size) {
    std::vector<uint8_t> b(size);
    if (size && !read(off, b.data(), b.size())) throw std::runtime_error("pak read failed");
    return b;
}

}  // namespace

Pak::Pak(ReadFn read, uint64_t file_size) : read_(std::move(read)) {
    if (file_size < kPakFooter) throw std::runtime_error("file too small for a pak");
    auto footer = read_range(read_, file_size - kPakFooter, kPakFooter);
    Cursor f{footer.data(), footer.size()};
    f.skip(16);
    bool encrypted_index = f.get<uint8_t>() != 0;
    if (f.get<uint32_t>() != kPakMagic) throw std::runtime_error("not a UE pak (magic)");
    version_ = f.get<uint32_t>();
    int64_t index_off = f.get<int64_t>();
    int64_t index_size = f.get<int64_t>();
    if (version_ != 11) throw std::runtime_error("pak version " + std::to_string(version_) + ", expected 11 (UE 4.27)");
    if (encrypted_index) throw std::runtime_error("encrypted pak index");
    if (index_off < 0 || index_size <= 0 || uint64_t(index_off + index_size) > file_size)
        throw std::runtime_error("bad pak index range");

    auto index = read_range(read_, uint64_t(index_off), uint64_t(index_size));
    Cursor r{index.data(), index.size()};
    r.fstring();          // mount point
    r.get<int32_t>();     // entry count
    r.get<uint64_t>();    // path hash seed
    if (r.get<uint32_t>()) { r.skip(8 + 8 + 20); }  // path hash index
    if (!r.get<uint32_t>()) throw std::runtime_error("pak has no full directory index");
    int64_t fdi_off = r.get<int64_t>();
    int64_t fdi_size = r.get<int64_t>();
    r.skip(20);
    int32_t enc_size = r.get<int32_t>();
    r.need(size_t(enc_size));
    encoded_.assign(r.p + r.o, r.p + r.o + enc_size);
    r.o += size_t(enc_size);
    int32_t nplain = r.get<int32_t>();
    for (int32_t i = 0; i < nplain; i++) {
        PakEntry e;
        e.offset = uint64_t(r.get<int64_t>());
        e.size = uint64_t(r.get<int64_t>());
        e.uncompressed_size = uint64_t(r.get<int64_t>());
        e.compression = r.get<uint32_t>();
        r.skip(20);
        if (e.compression) {
            uint32_t blocks = r.get<uint32_t>();
            r.skip(size_t(blocks) * 16);
        }
        e.encrypted = r.get<uint8_t>() != 0;
        r.get<uint32_t>();  // compression block size
        plain_.push_back(e);
    }

    if (fdi_off < 0 || fdi_size <= 0 || uint64_t(fdi_off + fdi_size) > file_size)
        throw std::runtime_error("bad pak directory index range");
    auto fdi = read_range(read_, uint64_t(fdi_off), uint64_t(fdi_size));
    Cursor d{fdi.data(), fdi.size()};
    int32_t dirs = d.get<int32_t>();
    for (int32_t i = 0; i < dirs; i++) {
        std::string dir = d.fstring();
        int32_t n = d.get<int32_t>();
        for (int32_t j = 0; j < n; j++) {
            std::string name = d.fstring();
            files_[dir + name] = d.get<int32_t>();
        }
    }
}

PakEntry Pak::decode(int32_t loc) const {
    if (loc < 0) {
        size_t i = size_t(-(int64_t(loc) + 1));
        if (i >= plain_.size()) throw std::runtime_error("bad pak entry location");
        return plain_[i];
    }
    Cursor c{encoded_.data(), encoded_.size(), size_t(loc)};
    uint32_t v = c.get<uint32_t>();
    if ((v & 0x3f) == 0x3f) c.get<uint32_t>();
    PakEntry e;
    e.compression = (v >> 23) & 0x3f;
    e.offset = (v & (1u << 31)) ? c.get<uint32_t>() : uint64_t(c.get<int64_t>());
    e.uncompressed_size = (v & (1u << 30)) ? c.get<uint32_t>() : uint64_t(c.get<int64_t>());
    e.size = e.uncompressed_size;
    if (e.compression) e.size = (v & (1u << 29)) ? c.get<uint32_t>() : uint64_t(c.get<int64_t>());
    e.encrypted = (v & (1u << 22)) != 0;
    return e;
}

bool Pak::find(const std::string& path, PakEntry& out) const {
    auto it = files_.find(path);
    if (it == files_.end()) return false;
    out = decode(it->second);
    return true;
}

std::vector<std::string> Pak::paths_ending_with(const std::string& suffix) const {
    std::vector<std::string> out;
    for (auto& kv : files_)
        if (kv.first.size() >= suffix.size() && kv.first.compare(kv.first.size() - suffix.size(), suffix.size(), suffix) == 0)
            out.push_back(kv.first);
    return out;
}

std::vector<uint8_t> Pak::read_file(const std::string& path) const {
    PakEntry e;
    if (!find(path, e)) throw std::runtime_error("not in pak: " + path);
    if (e.compression || e.encrypted) throw std::runtime_error("compressed or encrypted pak entry: " + path);
    return read_range(read_, e.offset + kPakDataHeader, e.size);
}

const char* stage_name(Stage s) {
    switch (s) {
        case Stage::VS: return "vs";
        case Stage::HS: return "hs";
        case Stage::DS: return "ds";
        case Stage::PS: return "ps";
        case Stage::GS: return "gs";
        case Stage::CS: return "cs";
        default: return "?";
    }
}

Stage stage_of(uint8_t f) {
    switch (f) {
        case 0: return Stage::VS;
        case 1: return Stage::HS;
        case 2: return Stage::DS;
        case 3: return Stage::PS;
        case 4: return Stage::GS;
        case 5: return Stage::CS;
        default: return Stage::Unknown;
    }
}

ShaderArchive parse_shader_archive(const std::vector<uint8_t>& data) {
    Cursor r{data.data(), data.size()};
    ShaderArchive a;
    a.version = r.get<uint32_t>();
    if (a.version != 2) throw std::runtime_error("shader archive version " + std::to_string(a.version) + ", expected 2");
    auto count = [&](size_t elem) {
        int32_t n = r.get<int32_t>();
        if (n < 0) throw std::runtime_error("bad array count");
        r.need(size_t(n) * elem);
        return size_t(n);
    };
    size_t maps = count(20);
    r.skip(maps * 20);
    size_t nhash = count(20);
    std::vector<std::string> hashes(nhash);
    static const char* hex = "0123456789abcdef";
    for (size_t i = 0; i < nhash; i++) {
        for (int k = 0; k < 20; k++) {
            uint8_t b = data[r.o + i * 20 + k];
            hashes[i].push_back(hex[b >> 4]);
            hashes[i].push_back(hex[b & 15]);
        }
    }
    r.skip(nhash * 20);
    size_t map_entries = count(16);
    r.skip(map_entries * 16);
    size_t nshaders = count(17);
    for (size_t i = 0; i < nshaders; i++) {
        ArchiveShader s;
        s.offset = r.get<uint64_t>();
        s.size = r.get<uint32_t>();
        s.uncompressed_size = r.get<uint32_t>();
        s.frequency = r.get<uint8_t>();
        a.shaders.push_back(s);
    }
    size_t preload = count(16);
    r.skip(preload * 16);
    size_t indices = count(4);
    r.skip(indices * 4);
    a.blob_start = r.o;
    if (nhash != nshaders || maps != map_entries) throw std::runtime_error("shader archive tables disagree");
    for (size_t i = 0; i < nshaders; i++) a.shaders[i].hash_hex = hashes[i];
    a.shader_map_count = maps;
    return a;
}

std::vector<uint8_t> shader_code(const std::vector<uint8_t>& data, const ShaderArchive& a, size_t i) {
    const ArchiveShader& s = a.shaders[i];
    uint64_t start = a.blob_start + s.offset;
    if (start + s.size > data.size()) return {};
    const uint8_t* src = data.data() + start;
    if (s.size == s.uncompressed_size) return std::vector<uint8_t>(src, src + s.size);
    std::vector<uint8_t> out(s.uncompressed_size);
    int got = LZ4_decompress_safe(reinterpret_cast<const char*>(src), reinterpret_cast<char*>(out.data()),
                                  int(s.size), int(s.uncompressed_size));
    if (got != int(s.uncompressed_size)) return {};
    return out;
}

std::vector<uint32_t> find_spirv(const std::vector<uint8_t>& code) {
    auto word_at = [&](size_t off) {
        uint32_t w;
        std::memcpy(&w, code.data() + off, 4);
        return w;
    };
    auto words_from = [&](size_t off, size_t bytes) {
        std::vector<uint32_t> w(bytes / 4);
        std::memcpy(w.data(), code.data() + off, w.size() * 4);
        return w;
    };
    const uint8_t magic[4] = {0x03, 0x02, 0x23, 0x07};
    auto next = [&](size_t from) -> size_t {
        auto it = std::search(code.begin() + std::min(from, code.size()), code.end(), magic, magic + 4);
        return it == code.end() ? size_t(-1) : size_t(it - code.begin());
    };
    size_t start = next(0);
    // TArray<uint32>: the int32 word count right before the magic; trust it when it fits.
    if (start != size_t(-1) && start >= 4) {
        int32_t words = int32_t(word_at(start - 4));
        if (words > 5 && start + size_t(words) * 4 <= code.size()) return words_from(start, size_t(words) * 4);
    }
    while (start != size_t(-1) && start + 20 <= code.size()) {
        size_t p = start + 20;
        while (p + 4 <= code.size()) {
            uint32_t wc = word_at(p) >> 16;
            if (wc == 0 || p + size_t(wc) * 4 > code.size()) break;
            p += size_t(wc) * 4;
        }
        if (p > start + 20) return words_from(start, p - start);
        start = next(start + 1);
    }
    return {};
}

namespace {

struct ByteReader {
    const std::vector<uint8_t>& b;
    size_t p = 0;
    void need(size_t n) const {
        if (p + n > b.size()) throw std::runtime_error("Vulkan shader header: truncated");
    }
    uint8_t u8() { need(1); return b[p++]; }
    uint16_t u16() { need(2); uint16_t v = uint16_t(b[p] | (b[p + 1] << 8)); p += 2; return v; }
    uint32_t u32() {
        need(4);
        uint32_t v = uint32_t(b[p]) | uint32_t(b[p + 1]) << 8 | uint32_t(b[p + 2]) << 16 | uint32_t(b[p + 3]) << 24;
        p += 4;
        return v;
    }
    uint32_t count() {
        uint32_t n = u32();
        if (n > 4096) throw std::runtime_error("Vulkan shader header: implausible array size");
        return n;
    }
    VkSpirvInfo spirv() { VkSpirvInfo s; s.descriptor_set_word = u32(); s.binding_word = u32(); return s; }
};

}  // namespace

VkShaderHeader parse_vulkan_header(const std::vector<uint8_t>& code) {
    ByteReader r{code};
    VkShaderHeader h;
    h.uniform_buffers.resize(r.count());
    for (auto& ub : h.uniform_buffers) {
        ub.layout_hash = r.u32();
        ub.constant_data_binding_index = r.u8();
        ub.flags[0] = r.u8();
        ub.flags[1] = r.u8();
        ub.resources.resize(r.count());
        for (auto& e : ub.resources) {
            e.source_ub_resource_index = r.u16();
            e.original_binding_index = r.u16();
            e.global_index = r.u16();
            e.ub_base_type = r.u8();
        }
    }
    h.globals.resize(r.count());
    for (auto& g : h.globals) {
        g.original_binding_index = r.u16();
        g.combined_sampler_alias = r.u16();
        g.type_index = r.u16();
        g.immutable_sampler = r.u8();
    }
    h.global_descriptor_types.resize(r.count());
    for (auto& t : h.global_descriptor_types) t = r.u8();
    h.packed_globals.resize(r.count());
    for (auto& v : h.packed_globals) v = r.u32();
    h.packed_ubs.resize(r.count());
    for (auto& pk : h.packed_ubs) {
        pk.size_bytes = r.u32();
        for (auto& x : pk.info) x = r.u8();
        pk.spirv = r.spirv();
    }
    for (int i = 0; i < 3; i++) {  // arrays that are empty in every 4.27 shader seen so far
        if (r.count() != 0) throw std::runtime_error("Vulkan shader header: unexpected non-empty array");
    }
    h.in_out_mask = r.u32();
    h.has_real_ubs = r.u32() != 0;
    r.need(20);
    r.p += 20;  // source hash
    h.spirv_crc = r.u32();
    if (r.count() != h.uniform_buffers.size()) throw std::runtime_error("Vulkan shader header: UB count mismatch");
    for (auto& ub : h.uniform_buffers) ub.spirv = r.spirv();
    if (r.count() != h.globals.size()) throw std::runtime_error("Vulkan shader header: global count mismatch");
    for (auto& g : h.globals) g.spirv = r.spirv();
    r.u32();
    r.u32();
    if (r.p + 4 > code.size() ||
        (code[r.p] | code[r.p + 1] << 8 | code[r.p + 2] << 16 | uint32_t(code[r.p + 3]) << 24) != kSpirvMagic)
        throw std::runtime_error("Vulkan shader header: SPIR-V does not follow the header");
    h.spirv_offset = r.p;
    return h;
}

namespace {

enum : uint32_t {
    OpName = 5, OpEntryPoint = 15, OpTypeImage = 25, OpTypeSampler = 26, OpTypeSampledImage = 27,
    OpTypeArray = 28, OpTypeRuntimeArray = 29, OpTypeStruct = 30, OpTypePointer = 32, OpVariable = 59,
    OpImageTexelPointer = 60, OpDecorate = 71,
    DecBlock = 2, DecBufferBlock = 3, DecBinding = 33, DecDescriptorSet = 34,
    ScUniformConstant = 0, ScUniform = 2, ScStorageBuffer = 12, DimBuffer = 5,
};

struct TypeInfo {
    char kind = 0;  // 'i' image, 's' sampler, 'c' sampled image, 'a' array, 't' struct
    uint32_t a = 0, b = 0;  // image: dim, sampled; array: element type
};

std::string literal(const uint32_t* w, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; i++)
        for (int k = 0; k < 4; k++) {
            char ch = char((w[i] >> (8 * k)) & 0xff);
            if (!ch) return s;
            s.push_back(ch);
        }
    return s;
}

}  // namespace

Layout remap_for_metal(std::vector<uint32_t>& w, uint32_t vertex_stream_slots) {
    if (w.size() < 5 || w[0] != kSpirvMagic) throw std::runtime_error("not SPIR-V");
    std::map<uint32_t, std::string> names;
    std::map<uint32_t, std::map<uint32_t, uint32_t>> decos;
    std::map<uint32_t, size_t> binding_pos;
    std::map<uint32_t, TypeInfo> types;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> ptrs;  // id -> (storage, pointee)
    struct Var { uint32_t id, ptr, storage; };
    std::vector<Var> vars;
    std::vector<uint32_t> texel_ptr_images;
    Layout L;
    bool have_model = false;
    for (size_t p = 5; p < w.size();) {
        uint32_t wc = w[p] >> 16, op = w[p] & 0xffff;
        if (wc == 0 || p + wc > w.size()) throw std::runtime_error("bad SPIR-V instruction");
        const uint32_t* o = &w[p + 1];
        size_t n = wc - 1;
        switch (op) {
            case OpName: if (n >= 1) names[o[0]] = literal(o + 1, n - 1); break;
            case OpEntryPoint:
                if (!have_model && n >= 1) {
                    static const Stage models[] = {Stage::VS, Stage::HS, Stage::DS, Stage::GS, Stage::PS, Stage::CS};
                    L.stage = o[0] < 6 ? models[o[0]] : Stage::Unknown;
                    have_model = true;
                }
                break;
            case OpDecorate:
                if (n >= 2) {
                    decos[o[0]][o[1]] = n > 2 ? o[2] : 1;
                    if (o[1] == DecBinding) binding_pos[o[0]] = p + 3;
                }
                break;
            case OpTypeImage: if (n >= 7) types[o[0]] = {'i', o[2], o[6]}; break;
            case OpTypeSampler: if (n >= 1) types[o[0]] = {'s'}; break;
            case OpTypeSampledImage: if (n >= 2) types[o[0]] = {'c', o[1]}; break;
            case OpTypeArray: case OpTypeRuntimeArray: if (n >= 2) types[o[0]] = {'a', o[1]}; break;
            case OpTypeStruct: if (n >= 1) types[o[0]] = {'t'}; break;
            case OpTypePointer: if (n >= 3) ptrs[o[0]] = {o[1], o[2]}; break;
            case OpVariable: if (n >= 3) vars.push_back({o[1], o[0], o[2]}); break;
            case OpImageTexelPointer: if (n >= 3) texel_ptr_images.push_back(o[2]); break;
            default: break;
        }
        p += wc;
    }

    for (auto& v : vars) {
        if (v.storage != ScUniformConstant && v.storage != ScUniform && v.storage != ScStorageBuffer) continue;
        if (!binding_pos.count(v.id)) continue;
        uint32_t pointee = ptrs.count(v.ptr) ? ptrs[v.ptr].second : 0;
        uint32_t t = pointee;
        while (types.count(t) && types[t].kind == 'a') t = types[t].a;
        std::string table, kind;
        if (v.storage == ScStorageBuffer) { table = "buffer"; kind = "storage_buffer"; }
        else if (v.storage == ScUniform) {
            table = "buffer";
            kind = decos[t].count(DecBufferBlock) ? "storage_buffer" : "uniform_buffer";
        } else if (types.count(t)) {
            const TypeInfo& ti = types[t];
            if (ti.kind == 's') { table = "sampler"; kind = "sampler"; }
            else if (ti.kind == 'c') throw std::runtime_error("combined image-samplers are not handled");
            else if (ti.kind == 'i') {
                table = "texture";
                if (ti.a == DimBuffer) kind = ti.b == 1 ? "texel_buffer" : "storage_texel_buffer";
                else kind = ti.b == 1 ? "sampled_image" : "storage_image";
            }
        }
        if (table.empty()) continue;
        Resource r;
        r.id = v.id;
        r.name = names.count(v.id) ? names[v.id] : names.count(pointee) ? names[pointee] : "_" + std::to_string(v.id);
        r.kind = kind;
        r.table = table;
        r.set = decos[v.id].count(DecDescriptorSet) ? decos[v.id][DecDescriptorSet] : 0;
        r.binding = decos[v.id][DecBinding];
        r.metal_index = 0;
        r.atomic_buffer_alias = kind == "storage_texel_buffer" &&
            std::find(texel_ptr_images.begin(), texel_ptr_images.end(), v.id) != texel_ptr_images.end();
        r.image_atomics = kind == "storage_image" &&
            std::find(texel_ptr_images.begin(), texel_ptr_images.end(), v.id) != texel_ptr_images.end();
        if (r.image_atomics) L.image_atomics = true;
        L.resources.push_back(r);
    }
    std::stable_sort(L.resources.begin(), L.resources.end(), [](const Resource& a, const Resource& b) {
        if (a.set != b.set) return a.set < b.set;
        if (a.binding != b.binding) return a.binding < b.binding;
        return a.id < b.id;
    });
    std::map<std::string, uint32_t>& nxt = L.counts;
    for (auto& r : L.resources) {
        if (r.atomic_buffer_alias) {
            uint32_t idx = std::max(nxt["texture"], nxt["buffer"]);
            r.metal_index = idx;
            nxt["texture"] = nxt["buffer"] = idx + 1;
            continue;
        }
        r.metal_index = nxt[r.table]++;
    }
    std::map<std::string, uint32_t> limits = {{"buffer", 31}, {"texture", 31}, {"sampler", 16}};
    if (L.stage == Stage::VS) limits["buffer"] -= vertex_stream_slots;
    for (auto& kv : limits)
        if (nxt.count(kv.first) && nxt[kv.first] > kv.second) L.over_limit[kv.first] = nxt[kv.first];
    if (!L.over_limit.empty()) {
        L.argument_buffers = true;
        std::map<uint32_t, uint32_t> per_set;
        for (auto& r : L.resources) r.metal_index = per_set[r.set]++;
    }
    for (auto& r : L.resources) w[binding_pos[r.id]] = r.metal_index;
    return L;
}

MslResult spirv_to_msl(std::vector<uint32_t> words) {
    MslResult out;
    try {
        out.layout = remap_for_metal(words);
        spirv_cross::CompilerMSL msl(std::move(words));
        auto opts = msl.get_msl_options();
        opts.platform = spirv_cross::CompilerMSL::Options::iOS;
        if (out.layout.image_atomics) opts.set_msl_version(3, 1);
        else opts.set_msl_version(2, 1);
        opts.enable_decoration_binding = true;
        opts.texture_buffer_native = true;
        opts.argument_buffers = out.layout.argument_buffers;
        msl.set_msl_options(opts);
        out.msl = msl.compile();
        for (auto& ep : msl.get_entry_points_and_stages()) {
            out.entry_point = msl.get_cleansed_entry_point_name(ep.name, ep.execution_model);
            break;
        }
        out.ok = true;
    } catch (const std::exception& e) {
        out.error = e.what();
    }
    return out;
}

}  // namespace votv
