// VotV Metal probe for iOS: pick your own VotV-WindowsNoEditor.pak in Files, and the app converts the
// game's Vulkan shaders to Metal on this device and asks the GPU driver to build them.
//
// For every shader (geometry shaders are skipped: Metal has none and the port does not use them):
//   1. SPIR-V -> MSL with the port's Metal layout (probe_core.cpp, same rules as tools/shaders/*.py),
//   2. MTLDevice newLibraryWithSource (front end),
//   3. a pipeline state (driver back end): compute pipeline for CS; render pipeline for VS with a
//      trivial fragment function; render pipeline for PS with a generated vertex function that writes
//      the PS inputs, colour formats taken from the PS outputs.
// The log keeps only counts and compiler messages with source text, names and numbers stripped, so it
// can be shared. Nothing from the pak is stored; the pak is read in place and never copied.
#import <Metal/Metal.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <fcntl.h>
#include <cctype>
#include <cstdio>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <map>
#include <regex>
#include <sstream>
#include <string>

#include "probe_core.h"

static std::string Sanitize(const std::string& msg) {
    static const std::regex quoted("'[^']*'");
    static const std::regex digits("[0-9]+");
    return std::regex_replace(std::regex_replace(msg, quoted, "'…'"), digits, "N");
}

// First compiler error line of an NSError, without file names or source.
static std::string FirstError(NSError* err) {
    if (!err) return "unknown error";
    std::string text = err.localizedDescription.UTF8String ?: "";
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        size_t p = line.find("error: ");
        if (p != std::string::npos) return Sanitize(line.substr(p + 7));
    }
    std::getline(std::istringstream(text), line);
    return Sanitize(line.substr(0, 160));
}

// Member lines of `struct <name> { ... };` in SPIRV-Cross output.
// Crash recovery. Some Metal checks abort the process instead of returning an NSError (seen on
// newComputePipelineStateWithFunction:, iOS 27 beta, A19 Pro). So before every shader the probe writes its
// key to probe-inflight.txt; if the app dies, the next launch moves that key to probe-crashed.txt and the
// next run skips it. stderr goes to metal-stderr.txt, so Metal's own failure message survives the abort.
static NSString* DocPath(NSString* name) {
    NSURL* docs = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return [docs URLByAppendingPathComponent:name].path;
}

static NSMutableSet<NSString*>* LoadCrashed() {
    NSString* t = [NSString stringWithContentsOfFile:DocPath(@"probe-crashed.txt") encoding:NSUTF8StringEncoding error:nil];
    NSMutableSet<NSString*>* set = [NSMutableSet set];
    for (NSString* line in [t componentsSeparatedByString:@"\n"])
        if (line.length) [set addObject:line];
    return set;
}

static void MarkInflight(const std::string& key) {
    int fd = open(DocPath(@"probe-inflight.txt").fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    ssize_t w = write(fd, key.data(), key.size());
    (void)w;
    close(fd);  // a write() that returned is in the kernel and survives abort()
}

static std::vector<std::string> StructMembers(const std::string& msl, const std::string& name) {
    std::vector<std::string> out;
    size_t s = msl.find("struct " + name + "\n");
    if (s == std::string::npos) return out;
    size_t a = msl.find('{', s), b = msl.find("};", s);
    if (a == std::string::npos || b == std::string::npos) return out;
    std::istringstream body(msl.substr(a + 1, b - a - 1));
    std::string line;
    while (std::getline(body, line))
        if (line.find(';') != std::string::npos) out.push_back(line);
    return out;
}

// A vertex function whose outputs match the fragment shader's [[stage_in]] struct (zeros everywhere).
static std::string StubVertexFor(const std::string& ps_msl, const std::string& ps_entry) {
    std::ostringstream o;
    o << "#include <metal_stdlib>\nusing namespace metal;\nstruct probe_vs_out {\n    float4 probe_pos [[position]];\n";
    static const std::regex user_attr("\\[\\[\\s*(user\\([^)]*\\))[^\\]]*\\]\\]");
    for (const std::string& line : StructMembers(ps_msl, ps_entry + "_in")) {
        std::smatch m;
        if (!std::regex_search(line, m, user_attr)) continue;  // builtins such as [[position]] come from the rasterizer
        std::string decl = line.substr(0, size_t(m.position(0)));
        o << decl << "[[" << m[1].str() << "]];\n";
    }
    o << "};\nvertex probe_vs_out probe_vs() { probe_vs_out o = {}; return o; }\n";
    return o.str();
}

static MTLVertexFormat VertexFormatFor(MTLDataType t) {
    switch (t) {
        case MTLDataTypeFloat: return MTLVertexFormatFloat;
        case MTLDataTypeFloat2: return MTLVertexFormatFloat2;
        case MTLDataTypeFloat3: return MTLVertexFormatFloat3;
        case MTLDataTypeHalf: return MTLVertexFormatHalf;
        case MTLDataTypeHalf2: return MTLVertexFormatHalf2;
        case MTLDataTypeHalf3: return MTLVertexFormatHalf3;
        case MTLDataTypeHalf4: return MTLVertexFormatHalf4;
        case MTLDataTypeInt: return MTLVertexFormatInt;
        case MTLDataTypeInt2: return MTLVertexFormatInt2;
        case MTLDataTypeInt3: return MTLVertexFormatInt3;
        case MTLDataTypeInt4: return MTLVertexFormatInt4;
        case MTLDataTypeUInt: return MTLVertexFormatUInt;
        case MTLDataTypeUInt2: return MTLVertexFormatUInt2;
        case MTLDataTypeUInt3: return MTLVertexFormatUInt3;
        case MTLDataTypeUInt4: return MTLVertexFormatUInt4;
        default: return MTLVertexFormatFloat4;
    }
}

@interface ProbeController : UIViewController <UIDocumentPickerDelegate>
@property(nonatomic, strong) UITextView* logView;
@property(nonatomic, strong) UIButton* pickButton;
@property(nonatomic, strong) UIButton* shareButton;
@property(nonatomic, strong) NSMutableString* log;
@property(nonatomic, strong) NSURL* logURL;
@end

@implementation ProbeController

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    self.log = [NSMutableString string];
    NSURL* docs = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    self.logURL = [docs URLByAppendingPathComponent:@"metal-probe-log.txt"];

    self.pickButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.pickButton setTitle:@"Выбрать VotV-WindowsNoEditor.pak" forState:UIControlStateNormal];
    [self.pickButton addTarget:self action:@selector(pick) forControlEvents:UIControlEventTouchUpInside];
    self.shareButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.shareButton setTitle:@"Поделиться логом" forState:UIControlStateNormal];
    [self.shareButton addTarget:self action:@selector(share) forControlEvents:UIControlEventTouchUpInside];
    self.logView = [[UITextView alloc] init];
    self.logView.editable = NO;
    self.logView.font = [UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular];

    UIStackView* buttons = [[UIStackView alloc] initWithArrangedSubviews:@[ self.pickButton, self.shareButton ]];
    buttons.axis = UILayoutConstraintAxisHorizontal;
    buttons.distribution = UIStackViewDistributionFillEqually;
    UIStackView* stack = [[UIStackView alloc] initWithArrangedSubviews:@[ buttons, self.logView ]];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 8;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:stack];
    UILayoutGuide* g = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:g.topAnchor constant:8],
        [stack.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-8],
        [stack.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:8],
        [stack.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-8],
    ]];
    [self append:@"VotV Metal probe. Выбери свой VotV-WindowsNoEditor.pak (0.10.x) в «Файлах»: он читается на месте, не копируется.\n"];
    [self deviceInfo];
    [self recoverFromCrash];
}

- (void)recoverFromCrash {
    NSFileManager* fm = NSFileManager.defaultManager;
    NSString* inflight = [NSString stringWithContentsOfFile:DocPath(@"probe-inflight.txt") encoding:NSUTF8StringEncoding error:nil];
    if (inflight.length) {
        NSString* crashed = DocPath(@"probe-crashed.txt");
        NSString* old = [NSString stringWithContentsOfFile:crashed encoding:NSUTF8StringEncoding error:nil] ?: @"";
        [[old stringByAppendingFormat:@"%@\n", inflight] writeToFile:crashed atomically:YES encoding:NSUTF8StringEncoding error:nil];
        [self append:[NSString stringWithFormat:@"Прошлый запуск упал на шейдере %@. Он будет пропущен, выбери pak ещё раз.\n", inflight]];
        [fm removeItemAtPath:DocPath(@"probe-inflight.txt") error:nil];
    }
    NSString* prevErr = [NSString stringWithContentsOfFile:DocPath(@"metal-stderr.txt") encoding:NSUTF8StringEncoding error:nil];
    if (inflight.length && prevErr.length) {
        NSArray<NSString*>* lines = [prevErr componentsSeparatedByString:@"\n"];
        NSMutableArray<NSString*>* keep = [NSMutableArray array];
        int tail = 0;  // Metal's failure text runs over several lines after "failed assertion"
        for (NSString* l in lines) {
            if ([l rangeOfString:@"failed assertion" options:NSCaseInsensitiveSearch].location != NSNotFound) tail = 8;
            if (tail > 0 && l.length) { [keep addObject:l]; tail--; }
        }
        NSRange r = NSMakeRange(keep.count > 12 ? keep.count - 12 : 0, MIN(keep.count, (NSUInteger)12));
        if (keep.count)
            [self append:[NSString stringWithFormat:@"Сообщение Metal перед падением:\n%@\n", [[keep subarrayWithRange:r] componentsJoinedByString:@"\n"]]];
    }
    NSString* ver = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"";
    NSString* seen = [NSString stringWithContentsOfFile:DocPath(@"probe-version.txt") encoding:NSUTF8StringEncoding error:nil];
    if (![ver isEqualToString:seen ?: @""]) {
        if (!inflight.length) [fm removeItemAtPath:DocPath(@"probe-crashed.txt") error:nil];  // new build: try them again
        [ver writeToFile:DocPath(@"probe-version.txt") atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
    NSUInteger n = LoadCrashed().count;
    if (n) [self append:[NSString stringWithFormat:@"Шейдеров в списке пропуска после падений: %lu\n", (unsigned long)n]];
    [fm removeItemAtPath:DocPath(@"metal-stderr-prev.txt") error:nil];
    [fm moveItemAtPath:DocPath(@"metal-stderr.txt") toPath:DocPath(@"metal-stderr-prev.txt") error:nil];
    if (freopen(DocPath(@"metal-stderr.txt").fileSystemRepresentation, "w", stderr)) setvbuf(stderr, nullptr, _IONBF, 0);
}

- (void)append:(NSString*)text {
    void (^ui)(void) = ^{
        [self.log appendString:text];
        self.logView.text = self.log;
        [self.logView scrollRangeToVisible:NSMakeRange(self.log.length ? self.log.length - 1 : 0, 1)];
        [self.log writeToURL:self.logURL atomically:YES encoding:NSUTF8StringEncoding error:nil];
    };
    if (NSThread.isMainThread) ui(); else dispatch_async(dispatch_get_main_queue(), ui);
}

- (void)deviceInfo {
    struct utsname u;
    uname(&u);
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    NSMutableString* s = [NSMutableString string];
    [s appendFormat:@"Устройство %s, iOS %@\nGPU %@\n", u.machine, UIDevice.currentDevice.systemVersion, dev.name];
    // No @available here or below: the Linux Theos toolchain has no __isOSVersionAtLeast to link against.
    int best = 0;  // supportsFamily is iOS 13+, the app needs iOS 14
    for (int f = 1; f <= 9; f++)
        if ([dev supportsFamily:(MTLGPUFamily)(MTLGPUFamilyApple1 + f - 1)]) best = f;
    [s appendFormat:@"MTLGPUFamilyApple%d (A13 = Apple6)\n", best];
    [s appendFormat:@"Argument buffers tier %d (больше 31 текстуры нужен Tier 2)\n", dev.argumentBuffersSupport == MTLArgumentBuffersTier2 ? 2 : 1];
    // The PC pak's textures are BC (DXT). Without hardware BC they must be transcoded for iOS.
    NSString* bc = @"нет данных (iOS < 16.4)";
    SEL bcSel = NSSelectorFromString(@"supportsBCTextureCompression");  // iOS 16.4+
    if ([(NSObject*)dev respondsToSelector:bcSel])
        bc = ((BOOL (*)(id, SEL))[(NSObject*)dev methodForSelector:bcSel])(dev, bcSel) ? @"да" : @"нет";
    [s appendFormat:@"Текстуры BC (как в pak для ПК): %@\n\n", bc];
    [self append:s];
}

- (void)pick {
    UIDocumentPickerViewController* p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeItem ] asCopy:NO];
    p.delegate = self;
    p.allowsMultipleSelection = NO;
    [self presentViewController:p animated:YES completion:nil];
}

- (void)share {
    UIActivityViewController* a = [[UIActivityViewController alloc] initWithActivityItems:@[ self.logURL ] applicationActivities:nil];
    a.popoverPresentationController.sourceView = self.shareButton;
    [self presentViewController:a animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    NSURL* url = urls.firstObject;
    if (!url) return;
    self.pickButton.enabled = NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BOOL scoped = [url startAccessingSecurityScopedResource];
        [self runOn:url];
        if (scoped) [url stopAccessingSecurityScopedResource];
        dispatch_async(dispatch_get_main_queue(), ^{ self.pickButton.enabled = YES; });
    });
}

- (void)runOn:(NSURL*)url {
    int fd = open(url.fileSystemRepresentation, O_RDONLY);
    if (fd < 0) { [self append:@"Не удалось открыть файл.\n"]; return; }
    struct stat st;
    fstat(fd, &st);
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    MTLCompileOptions* copts = [MTLCompileOptions new];
    copts.languageVersion = MTLLanguageVersion2_1;
    NSDate* t0 = [NSDate date];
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
        [self append:[NSString stringWithFormat:@"pak v%u, файлов %zu\n", pak.version(), pak.file_count()]];
        auto paths = pak.paths_ending_with("-SF_VULKAN_SM5.ushaderbytecode");
        if (paths.empty()) [self append:@"В pak нет архивов Vulkan-шейдеров.\n"];
        for (const std::string& path : paths) {
            std::vector<uint8_t> data = pak.read_file(path);
            votv::ShaderArchive a = votv::parse_shader_archive(data);
            std::string arch = path.substr(path.find("ShaderArchive-") + 14);
            arch = arch.substr(0, arch.find('-'));
            [self append:[NSString stringWithFormat:@"\n%s: %zu шейдеров\n", arch.c_str(), a.shaders.size()]];
            // per stage: converted, library, pipeline; errors by step
            std::map<std::string, int> msl_ok, lib_ok, pso_ok, skipped, ab_ok, msl31;
            MTLCompileOptions* copts31 = nil;
            std::map<std::string, int> errors;
            NSMutableSet<NSString*>* crashed = LoadCrashed();
            for (size_t i = 0; i < a.shaders.size(); i++) {
                @autoreleasepool {
                    votv::Stage stage = votv::stage_of(a.shaders[i].frequency);
                    std::string sn = votv::stage_name(stage);
                    if (stage != votv::Stage::VS && stage != votv::Stage::PS && stage != votv::Stage::CS) { skipped[sn]++; continue; }
                    auto code = votv::shader_code(data, a, i);
                    auto spv = code.empty() ? std::vector<uint32_t>() : votv::find_spirv(code);
                    if (spv.empty()) { errors[sn + " SPIR-V: not found or bad compression"]++; continue; }
                    votv::MslResult r = votv::spirv_to_msl(std::move(spv));
                    if (!r.ok) { errors[sn + " SPIRV-Cross: " + Sanitize(r.error)]++; continue; }
                    msl_ok[sn]++;
                    char keybuf[96];
                    std::snprintf(keybuf, sizeof keybuf, "%s %05zu %s %.16s", arch.c_str(), i, sn.c_str(), a.shaders[i].hash_hex.c_str());
                    if ([crashed containsObject:@(keybuf)]) { errors[sn + " пропущен: на нём падал прошлый запуск"]++; continue; }
                    MarkInflight(keybuf);
                    NSError* err = nil;
                    // MSL 3.1 for real texture atomics (see Layout::image_atomics); iOS 17+, so not on older phones.
                    MTLCompileOptions* useOpts = copts;
                    if (r.layout.image_atomics) {
                        if (!copts31) {
                            copts31 = [MTLCompileOptions new];
                            copts31.languageVersion = (MTLLanguageVersion)((3 << 16) | 1);  // MTLLanguageVersion3_1, not in the iOS 16.5 SDK
                        }
                        useOpts = copts31;
                        msl31[sn]++;
                    }
                    id<MTLLibrary> lib = [dev newLibraryWithSource:@(r.msl.c_str()) options:useOpts error:&err];
                    id<MTLFunction> fn = lib ? [lib newFunctionWithName:@(r.entry_point.c_str())] : nil;
                    if (!fn) { errors[sn + " library: " + FirstError(err)]++; continue; }
                    lib_ok[sn]++;
                    id pso = nil;
                    if (stage == votv::Stage::CS) {
                        if (fn.functionType != MTLFunctionTypeKernel) { errors["cs not a kernel function"]++; continue; }
                        pso = [dev newComputePipelineStateWithFunction:fn error:&err];
                    } else {
                        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
                        if (stage == votv::Stage::VS) {
                            static id<MTLFunction> trivialFs;
                            if (!trivialFs) {
                                id<MTLLibrary> l = [dev newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nfragment float4 probe_fs() { return float4(0); }\n" options:copts error:nil];
                                trivialFs = [l newFunctionWithName:@"probe_fs"];
                            }
                            d.vertexFunction = fn;
                            d.fragmentFunction = trivialFs;
                            // Layered rendering (one-pass point-light shadows write the cube face from the VS):
                            // Metal wants the primitive class up front. The engine's MetalRHI must do the same.
                            if (r.msl.find("[[render_target_array_index]]") != std::string::npos)
                                d.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
                            d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
                            if (fn.vertexAttributes.count) {
                                MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
                                for (MTLVertexAttribute* va in fn.vertexAttributes) {
                                    if (!va.active) continue;
                                    vd.attributes[va.attributeIndex].format = VertexFormatFor(va.attributeType);
                                    vd.attributes[va.attributeIndex].offset = 0;
                                    vd.attributes[va.attributeIndex].bufferIndex = 30;
                                }
                                vd.layouts[30].stride = 64;
                                d.vertexDescriptor = vd;
                            }
                        } else {
                            id<MTLLibrary> vl = [dev newLibraryWithSource:@(StubVertexFor(r.msl, r.entry_point).c_str()) options:copts error:&err];
                            id<MTLFunction> vs = [vl newFunctionWithName:@"probe_vs"];
                            if (!vs) { errors["ps probe vertex stub: " + FirstError(err)]++; continue; }
                            d.vertexFunction = vs;
                            d.fragmentFunction = fn;
                            static const std::regex color("^\\s*(\\w+)\\s+\\w+\\s*\\[\\[color\\((\\d+)\\)");
                            for (const std::string& line : StructMembers(r.msl, r.entry_point + "_out")) {
                                std::smatch m;
                                if (std::regex_search(line, m, color)) {
                                    std::string t = m[1].str();
                                    int idx = std::stoi(m[2].str());
                                    // A colour output needs at least as many components as its pixel format,
                                    // so pick R / RG / RGBA by the output's width (float, float2, float3/4).
                                    int comps = (!t.empty() && std::isdigit(static_cast<unsigned char>(t.back()))) ? t.back() - '0' : 1;
                                    bool u = t.rfind("uint", 0) == 0 || t.rfind("ushort", 0) == 0;
                                    bool si = !u && (t.rfind("int", 0) == 0 || t.rfind("short", 0) == 0);
                                    // float3: Metal has no RGB16Float, and RGBA wants 4 components, so RG11B10Float.
                                    MTLPixelFormat pf = comps == 3 && !u && !si ? MTLPixelFormatRG11B10Float
                                                      : comps >= 3 ? (u ? MTLPixelFormatRGBA32Uint : si ? MTLPixelFormatRGBA32Sint : MTLPixelFormatRGBA16Float)
                                                      : comps == 2 ? (u ? MTLPixelFormatRG32Uint : si ? MTLPixelFormatRG32Sint : MTLPixelFormatRG16Float)
                                                                   : (u ? MTLPixelFormatR32Uint : si ? MTLPixelFormatR32Sint : MTLPixelFormatR16Float);
                                    if (idx < 8) d.colorAttachments[idx].pixelFormat = pf;
                                } else if (line.find("[[depth(") != std::string::npos) {
                                    d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
                                }
                            }
                        }
                        pso = [dev newRenderPipelineStateWithDescriptor:d error:&err];
                    }
                    if (!pso) { errors[sn + " pipeline: " + FirstError(err)]++; continue; }
                    pso_ok[sn]++;
                    if (r.layout.argument_buffers) ab_ok[sn]++;
                }
                if ((i + 1) % 250 == 0)
                    [self append:[NSString stringWithFormat:@"  %zu / %zu\n", i + 1, a.shaders.size()]];
            }
            NSMutableString* s = [NSMutableString string];
            for (const char* sn : {"vs", "ps", "cs"})
                [s appendFormat:@"  %s: MSL %d, библиотека %d, пайплайн %d\n", sn, msl_ok[sn], lib_ok[sn], pso_ok[sn]];
            for (auto& kv : ab_ok) [s appendFormat:@"  из них с argument buffers (%s): %d\n", kv.first.c_str(), kv.second];
            for (auto& kv : msl31) [s appendFormat:@"  из них на MSL 3.1 ради атомиков в текстурах (%s): %d\n", kv.first.c_str(), kv.second];
            for (auto& kv : skipped) [s appendFormat:@"  пропущено %s: %d\n", kv.first.c_str(), kv.second];
            if (errors.empty()) [s appendString:@"  ошибок нет\n"];
            for (auto& kv : errors) [s appendFormat:@"  ошибка x%d: %@\n", kv.second, @(kv.first.c_str())];  // UTF-8, %s is not
            [self append:s];
        }
    } catch (const std::exception& e) {
        [self append:[NSString stringWithFormat:@"Ошибка: %s\n", e.what()]];
    }
    close(fd);
    [NSFileManager.defaultManager removeItemAtPath:DocPath(@"probe-inflight.txt") error:nil];
    [self append:[NSString stringWithFormat:@"\nГотово за %.0f с. Лог: «Файлы» > VotV Metal Probe > metal-probe-log.txt\n", -t0.timeIntervalSinceNow]];
}

@end

@interface ProbeAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation ProbeAppDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [ProbeController new];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([ProbeAppDelegate class]));
    }
}
