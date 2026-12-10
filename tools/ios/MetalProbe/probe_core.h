// VotV Metal probe: turn the Vulkan shader archives inside the player's own pak into Metal Shading
// Language, on the player's device. Same pipeline as tools/shaders/*.py (pak index -> shader archive ->
// LZ4 -> SPIR-V -> Metal resource layout -> SPIRV-Cross MSL), in plain C++17 so it runs on iOS.
//
// BYOA: everything this code reads or produces is the player's game content. It is never part of the
// repository, a CI artifact or the app bundle; the app reads it from the pak the player picks.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace votv {

// Random-access reader over the pak: read(offset, dst, size) -> true when all bytes were read.
using ReadFn = std::function<bool(uint64_t, void*, size_t)>;

struct PakEntry {
    uint64_t offset = 0;  // of the in-data entry header
    uint64_t size = 0;
    uint64_t uncompressed_size = 0;
    uint32_t compression = 0;
    bool encrypted = false;
};

class Pak {
public:
    // Throws std::runtime_error on anything this reader does not handle (UE 4.27, pak v11,
    // unencrypted index with a full directory index; the VotV 0.10.x pak is like that).
    Pak(ReadFn read, uint64_t file_size);
    uint32_t version() const { return version_; }
    size_t file_count() const { return files_.size(); }
    bool find(const std::string& path, PakEntry& out) const;
    // Every path that ends with `suffix`.
    std::vector<std::string> paths_ending_with(const std::string& suffix) const;
    // Whole uncompressed, unencrypted entry.
    std::vector<uint8_t> read_file(const std::string& path) const;

private:
    PakEntry decode(int32_t location) const;
    ReadFn read_;
    uint32_t version_ = 0;
    std::vector<uint8_t> encoded_;
    std::vector<PakEntry> plain_;
    std::map<std::string, int32_t> files_;
};

enum class Stage { VS, HS, DS, PS, GS, CS, Unknown };
const char* stage_name(Stage s);

struct ArchiveShader {
    uint64_t offset;
    uint32_t size;
    uint32_t uncompressed_size;
    uint8_t frequency;
    std::string hash_hex;  // FSHAHash of the shader, hex
};

struct ShaderArchive {
    uint32_t version = 0;
    std::vector<ArchiveShader> shaders;
    size_t shader_map_count = 0;
    size_t blob_start = 0;
};

// UE 4.25-4.27 FSerializedShaderArchive (version 2). Throws on a malformed archive.
ShaderArchive parse_shader_archive(const std::vector<uint8_t>& data);
Stage stage_of(uint8_t frequency);
// Decompressed shader code (LZ4 when size != uncompressed size). Empty on failure.
std::vector<uint8_t> shader_code(const std::vector<uint8_t>& data, const ShaderArchive& a, size_t i);
// SPIR-V module inside a Vulkan shader blob, as words. Empty when there is none.
std::vector<uint32_t> find_spirv(const std::vector<uint8_t>& code);

// Header that UE 4.27's Vulkan shader compiler writes in front of the SPIR-V (FVulkanShaderHeader).
// Layout worked out from the bytes of shader archives, not from engine source; field names follow what
// each value does. It ties every SPIR-V descriptor binding to the engine-side index the RHI binds it by.
struct VkSpirvInfo {
    uint32_t descriptor_set_word = ~0u;  // word index (from the SPIR-V start) of the DescriptorSet operand
    uint32_t binding_word = ~0u;         // word index of the Binding operand; ~0u: not bound in SPIR-V
    bool bound() const { return binding_word != ~0u; }
};
struct VkUBResource {
    uint16_t source_ub_resource_index;  // member index inside the uniform buffer struct
    uint16_t original_binding_index;    // engine SRV/sampler index
    uint16_t global_index;              // index into VkShaderHeader::globals
    uint8_t ub_base_type;               // EUniformBufferBaseType of the member
};
struct VkUniformBuffer {
    uint32_t layout_hash;
    uint8_t constant_data_binding_index;
    uint8_t flags[2];
    std::vector<VkUBResource> resources;
    VkSpirvInfo spirv;
};
struct VkGlobal {
    uint16_t original_binding_index;          // engine BaseIndex of the parameter
    uint16_t combined_sampler_alias = 0xffff; // 0xffff: none
    uint16_t type_index;                      // into global_descriptor_types
    uint8_t immutable_sampler;
    VkSpirvInfo spirv;
};
struct VkPackedUB {
    uint32_t size_bytes;
    uint8_t info[3];
    VkSpirvInfo spirv;
};
struct VkShaderHeader {
    std::vector<VkUniformBuffer> uniform_buffers;
    std::vector<VkGlobal> globals;
    std::vector<uint8_t> global_descriptor_types;
    std::vector<uint32_t> packed_globals;
    std::vector<VkPackedUB> packed_ubs;
    uint32_t in_out_mask = 0;
    bool has_real_ubs = false;
    uint32_t spirv_crc = 0;
    size_t spirv_offset = 0;  // byte offset of the SPIR-V magic inside the shader code
};
// Parses the header at the start of `code`. Throws std::runtime_error when the bytes do not end right
// at the SPIR-V magic, so a layout change shows up as an error instead of wrong bindings.
VkShaderHeader parse_vulkan_header(const std::vector<uint8_t>& code);

struct Resource {
    uint32_t id;
    std::string name;
    std::string kind;   // uniform_buffer, storage_buffer, texel_buffer, storage_texel_buffer, sampled_image, storage_image, sampler
    std::string table;  // buffer, texture, sampler
    uint32_t set;
    uint32_t binding;
    uint32_t metal_index;
    bool atomic_buffer_alias;
    bool image_atomics = false;  // storage_image (not a texel buffer) used with atomics
};

struct Layout {
    Stage stage = Stage::Unknown;
    std::vector<Resource> resources;
    std::map<std::string, uint32_t> counts;  // next free index per table
    std::map<std::string, uint32_t> over_limit;
    bool argument_buffers = false;
    // Some storage image is used with atomics. Before MSL 3.1 SPIRV-Cross emulates that with a device
    // buffer aliasing the texture, which only works for a texture made from a buffer; an iPhone 17 Pro
    // (iOS 27 beta) aborts in compute pipeline validation on such a shader. MSL 3.1 has real texture
    // atomics (iOS 17+), so spirv_to_msl uses it for these shaders.
    bool image_atomics = false;
};

// Same rules as tools/shaders/metal_remap.py. Rewrites the Binding decorations of `words` in place.
// Past the iOS per-stage limits it switches to argument buffers (one [[id(n)]] sequence per set).
Layout remap_for_metal(std::vector<uint32_t>& words, uint32_t vertex_stream_slots = 8);

struct MslResult {
    bool ok = false;
    std::string msl;
    std::string entry_point;  // function name in the MSL (SPIRV-Cross renames main -> main0)
    std::string error;
    Layout layout;
};

// SPIR-V -> MSL for iOS with the Metal layout above: MSL 2.1, or 3.1 when layout.image_atomics.
MslResult spirv_to_msl(std::vector<uint32_t> words);

}  // namespace votv
