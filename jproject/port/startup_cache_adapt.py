"""Keep native pipeline warmup, with main-thread window servicing and progress."""
from pathlib import Path
import hashlib

def reuse_preloaded_shader(original):
    """Avoid repeated SPIR-V reads for already admitted shader modules."""
    start = original.index('    std::vector<u32> spv{};', original.index('bool PipelineCache::LoadPipelineStage('))
    end = original.index('    infos[stage] = &it_pgm.value()->info;', start)
    before = original[start:end]
    if (before.count('Storage::DataBase::Instance().Load(') != 1 or
        before.count('CompileSPV(spv, instance.GetDevice())') != 2 or
        before.count('if (perm_idx != idx)') != 1):
        raise RuntimeError('Preloaded shader reuse anchor changed')
    after = '''    vk::ShaderModule module{};
    auto it_pgm = program_cache.find(program->info.pgm_hash);
    if (it_pgm != program_cache.end()) {
        const auto& it = std::ranges::find(it_pgm.value()->modules, spec, &Program::Module::spec);
        if (it != it_pgm.value()->modules.end()) {
            // Preserve the original cache-generation/index compatibility gate.
            const auto idx = std::distance(it_pgm.value()->modules.begin(), it);
            if (perm_idx != idx) {
                LOG_WARNING(Render_Vulkan,
                            "Cached permutation {} of {}_{:x} conflicts with index {}, skipping "
                            "preload",
                            perm_idx, program->info.hw_stage, program->info.pgm_hash, idx);
                return false;
            }
            module = it->module;
        }
    }
    if (!module) {
        std::vector<u32> spv{};
        Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary,
                                           fmt::format("{:#018x}_{}", program->info.pgm_hash, perm_idx),
                                           spv);
        if (spv.empty()) {
            return false;
        }
        // Keep missing binaries from admitting an empty program.
        if (it_pgm == program_cache.end()) {
            auto [inserted, is_new] = program_cache.try_emplace(program->info.pgm_hash);
            it_pgm = inserted;
            module = CompileSPV(spv, instance.GetDevice());
            it_pgm.value() = std::move(program);
        } else {
            module = CompileSPV(spv, instance.GetDevice());
        }
    }
    // Metadata Programs on cache hits are temporary; bind cached specs to
    // their owning Program instead of retaining a dangling Info pointer.
    spec.info = &it_pgm.value()->info;
    it_pgm.value()->InsertPermut(module, std::move(spec), perm_idx);

'''
    return original[:start] + after + original[end:]


def adapt_startup_cache(src, out):
    evidence = {}
    def write(name, relative, edits, prefix=''):
        original = (src / relative).read_text(encoding='utf-8')
        result = original
        for before, after in edits:
            if result.count(before) != 1:
                raise RuntimeError('Startup adapter anchor changed: ' + name + ' / ' + before[:65])
            result = result.replace(before, after)
        if name == 'vk_pipeline_serialization.cpp':
            # Registration only runs for a session still accepting writes.
            check = 'Storage::DataBase::Instance().IsOpened()'
            if result.count(check) != 4:
                raise RuntimeError('Shader writer registration changed')
            result = result.replace(check, 'Storage::IsAccepting()')
            result = reuse_preloaded_shader(result)
        result = prefix + result
        dest = out / name
        if not dest.exists() or dest.read_text(encoding='utf-8') != result:
            dest.write_text(result, encoding='utf-8')
        evidence[name] = dict(source=relative,
            original_sha256=hashlib.sha256(original.encode()).hexdigest(),
            adapted_sha256=hashlib.sha256(result.encode()).hexdigest())

    headers = Path(__file__).parent
    driver_cache = f'#include "{(headers / "driver_pipeline_cache.hpp").as_posix()}"\n'
    shader_cache = f'#include "{(headers / "shader_cache_persistence.hpp").as_posix()}"\n'
    profile = f'#include "{(headers / "pipeline_creation_profile.hpp").as_posix()}"\n'
    pipeline_binding = f'#include "{(headers / "render_pipeline_binding.hpp").as_posix()}"\n'
    feedback = ('#include "video_core/renderer_vulkan/vk_platform.h"\n'
                f'#include "{(headers / "startup_pipeline_feedback.hpp").as_posix()}"\n')

    # Use the same device cache for the serialized preload and live creation.
    write('vk_pipeline_cache.cpp', 'src/video_core/renderer_vulkan/vk_pipeline_cache.cpp', [
        ('    WarmUp();\n\n    auto [cache_result, cache] = instance.GetDevice().createPipelineCacheUnique({});',
         '    auto [cache_result, cache] =\n'
         '        JStarsDriverCache::Create(instance, EmulatorSettings.IsPipelineCacheEnabled());'),
        ('    pipeline_cache = std::move(cache);', '''    pipeline_cache = std::move(cache);
    WarmUp();
    if (EmulatorSettings.IsPipelineCacheEnabled() && pipeline_cache) {
        JStarsDriverCache::Save(instance, *pipeline_cache);
    }'''),
        ('LOG_INFO(Render_Vulkan, "Compiling graphics pipeline',
         'LOG_DEBUG(Render_Vulkan, "Compiling graphics pipeline'),
        ('LOG_INFO(Render_Vulkan, "Compiling {} shader',
         'LOG_DEBUG(Render_Vulkan, "Compiling {} shader'),
        ('        GraphicsPipeline::SerializationSupport sdata{};',
         '        const JStarsPipelineProfile::Creation creation{"graphics", pipeline_hash};\n'
         '        GraphicsPipeline::SerializationSupport sdata{};'),
        ('        ComputePipeline::SerializationSupport sdata{};',
         '        const JStarsPipelineProfile::Creation creation{"compute", pipeline_hash};\n'
         '        ComputePipeline::SerializationSupport sdata{};'),
        ('    DumpShader(code, info.pgm_hash, info.hw_stage, perm_idx, "bin");',
         '    const JStarsPipelineProfile::Creation creation{"shader", info.pgm_hash};\n'
         '    DumpShader(code, info.pgm_hash, info.hw_stage, perm_idx, "bin");'),
        ('    auto patch = GetShaderPatch(info.pgm_hash, info.hw_stage, perm_idx, "spv");',
         '    const bool patch_shaders = EmulatorSettings.IsPatchShaders();\n'
         '    const bool collect_shaders = EmulatorSettings.IsShaderCollect();\n'
         '    const auto patch = patch_shaders || collect_shaders\n'
         '        ? GetShaderPatch(info.pgm_hash, info.hw_stage, perm_idx, "spv")\n'
         '        : std::nullopt;'),
        ('    const bool is_patched = patch && EmulatorSettings.IsPatchShaders();',
         '    const bool is_patched = patch && patch_shaders;'),
        ('    if (EmulatorSettings.IsShaderCollect()) {\n        DebugState.CollectShader(name, info.sw_stage, module, spv, code,',
         '    if (collect_shaders) {\n        DebugState.CollectShader(name, info.sw_stage, module, spv, code,'),
        ('    RegisterShaderBinary(std::move(spv), info.pgm_hash, perm_idx);\n\n    const auto name',
         '    const auto name'),
        ('                                 patch ? *patch : std::span<const u32>{}, is_patched);\n    }\n    return module;',
         '                                 patch ? *patch : std::span<const u32>{}, is_patched);\n    }\n'
         '    RegisterShaderBinary(std::move(spv), info.pgm_hash, perm_idx);\n    return module;'),
        ('    return new_module;', '    JStarsGraphicsPipeline::InvalidateShaders();\n    return new_module;'),
    ], driver_cache + profile + pipeline_binding)

    write('vk_graphics_pipeline.cpp', 'src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp', [
        ('    const vk::GraphicsPipelineCreateInfo pipeline_info = {\n        .pNext = &pipeline_rendering_ci,',
         '''    JStarsStartup::PipelineMeasurement measurement;
    const vk::GraphicsPipelineCreateInfo pipeline_info = {
        .pNext = measurement.Begin(&pipeline_rendering_ci),'''),
        ('        device.createGraphicsPipelineUnique(pipeline_cache, pipeline_info);',
         '        device.createGraphicsPipelineUnique(pipeline_cache, pipeline_info);\n'
         '    measurement.Finish();'),
    ], feedback)

    write('vk_compute_pipeline.cpp', 'src/video_core/renderer_vulkan/vk_compute_pipeline.cpp', [
        ('    const vk::ComputePipelineCreateInfo compute_pipeline_ci = {',
         '''    JStarsStartup::PipelineMeasurement measurement;
    const vk::ComputePipelineCreateInfo compute_pipeline_ci = {
        .pNext = measurement.Begin(),'''),
        ('        instance.GetDevice().createComputePipelineUnique(pipeline_cache, compute_pipeline_ci);',
         '        instance.GetDevice().createComputePipelineUnique(pipeline_cache, compute_pipeline_ci);\n'
         '    measurement.Finish();'),
    ], feedback)

    write('emulator.cpp', 'src/emulator.cpp', [
        ('    while (window->IsOpen()) {\n        window->WaitEvent();\n    }\n\n    std::quick_exit(0);',
         '    while (window->IsOpen()) {\n        window->WaitEvent();\n    }\n\n'
         '    if (presenter) presenter->GetRasterizer().GetPipelineCache().Sync();\n'
         '    std::quick_exit(0);')
    ], '#include "video_core/renderer_vulkan/vk_presenter.h"\n'
       '#include "video_core/renderer_vulkan/vk_rasterizer.h"\n'
       '#include "video_core/renderer_vulkan/vk_pipeline_cache.h"\n'
       'extern std::unique_ptr<Vulkan::Presenter> presenter;\n')

    write('cache_storage.cpp', 'src/video_core/cache_storage.cpp', [
        ('''std::mutex submit_mutex{};
u32 num_requests{};
std::condition_variable_any request_cv{};
std::queue<std::packaged_task<void()>> req_queue{};
std::mutex m_request{};''', '''std::mutex submit_mutex{};
std::mutex lifecycle_mutex{};
std::atomic<bool> accepting_requests{};
std::atomic<bool> cache_write_failed{};
std::condition_variable_any request_cv{};
std::queue<std::packaged_task<void()>> req_queue{};'''),
        ('''    while (!stoken.stop_requested()) {
        {
            std::unique_lock lk{submit_mutex};
            Common::CondvarWait(request_cv, lk, stoken, [&] { return num_requests; });
        }

        if (stoken.stop_requested()) {
            break;
        }

        while (num_requests) {
            std::packaged_task<void()> request{};
            {
                std::scoped_lock lock{m_request};
                if (req_queue.empty()) {
                    continue;
                }
                request = std::move(req_queue.front());
                req_queue.pop();
            }

            if (request.valid()) {
                request();
                request.get_future().wait();
            }

            --num_requests;
        }
    }''', '''    for (;;) {
        std::packaged_task<void()> request;
        {
            std::unique_lock lock{submit_mutex};
            Common::CondvarWait(request_cv, lock, stoken, [] { return !req_queue.empty(); });
            // Close stops accepting new jobs before requesting stop. Drain
            // every accepted write before the archive is finalized.
            if (req_queue.empty()) {
                return;
            }
            request = std::move(req_queue.front());
            req_queue.pop();
        }
        request();
    }'''),
        ('namespace Storage {\n\nvoid ProcessIO',
         'namespace Storage {\n\nbool IsAccepting() {\n'
         '    return accepting_requests.load(std::memory_order_acquire) &&\n'
         '           !cache_write_failed.load(std::memory_order_acquire);\n}\n\nvoid ProcessIO'),
        ('void DataBase::Open() {\n    if (opened) {',
         'void DataBase::Open() {\n    const std::scoped_lock lifecycle{lifecycle_mutex};\n    if (opened) {'),
        ('''        if (!mz_zip_reader_init_file(&zip_ar, cache_path.string().c_str(),
                                     MZ_ZIP_FLAG_READ_ALLOW_WRITING) ||
            !mz_zip_validate_archive(&zip_ar, 0)) {''',
         '''        // miniz takes UTF-8 on Windows. The reader checks the central directory.
        // Each entry actually used is checked during extraction instead of
        // decompressing the entire archive once to validate and again to load.
        const auto archive_path = PathToUTF8String(cache_path);
        ar_is_read_only = true;
        if (!mz_zip_reader_init_file(&zip_ar, archive_path.c_str(),
                                     MZ_ZIP_FLAG_READ_ALLOW_WRITING)) {'''),
        ('''                     cache_path.string().c_str());
            mz_zip_reader_end(&zip_ar);
            mz_zip_writer_init_file(&zip_ar, cache_path.string().c_str(), 0);''',
         '''                     archive_path);
            mz_zip_reader_end(&zip_ar);
            if (!mz_zip_writer_init_file(&zip_ar, archive_path.c_str(), 0)) {
                return;
            }
            ar_is_read_only = false;'''),
        ('''        if (!std::filesystem::exists(cache_path)) {
            std::filesystem::create_directories(cache_path);
        }''',
         '''        std::error_code error;
        std::filesystem::create_directories(cache_path, error);
        if (error) {
            LOG_WARNING(Render, "Shader cache is unavailable: {}", error.message());
            return;
        }'''),
        ('''        mz_zip_writer_finalize_archive(&zip_ar);
        mz_zip_writer_end(&zip_ar);''',
         '''        if (ar_is_read_only) {
            mz_zip_reader_end(&zip_ar);
        } else {
            mz_zip_writer_finalize_archive(&zip_ar);
            mz_zip_writer_end(&zip_ar);
        }'''),
        ('    io_worker = std::jthread{ProcessIO};\n    opened = true;',
         '    io_worker = std::jthread{ProcessIO};\n    opened = true;\n'
         '    const std::scoped_lock lock{submit_mutex};\n    cache_write_failed = false;\n'
         '    accepting_requests = true;'),
        ('void DataBase::Close() {\n    if (!IsOpened()) {',
         'void DataBase::Close() {\n    const std::scoped_lock lifecycle{lifecycle_mutex};\n    if (!IsOpened()) {'),
        ('    io_worker.request_stop();',
         '    {\n        const std::scoped_lock lock{submit_mutex};\n'
         '        accepting_requests = false;\n    }\n    io_worker.request_stop();'),
        ('''    {
        auto request = std::packaged_task<void()>{[=]() {
            auto path{path_};
            path.replace_extension(GetBlobFileExtension(type));
            if (EmulatorSettings.IsPipelineCacheArchived()) {
                ASSERT_MSG(!ar_is_read_only,
                           "The archive is read-only. Did you forget to call `FinishPreload`?");
                if (!mz_zip_writer_add_mem(&zip_ar, path.string().c_str(), v.data(),
                                           v.size() * sizeof(T), MZ_BEST_COMPRESSION)) {
                    LOG_ERROR(Render, "Failed to add {} to the archive", path.string().c_str());
                }
            } else {
                using namespace Common::FS;
                const auto file = IOFile{path, FileAccessMode::Create};
                file.Write(v);
            }
        }};
        std::scoped_lock lock{m_request};
        req_queue.emplace(std::move(request));
    }

    std::scoped_lock lk{submit_mutex};
    ++num_requests;
    request_cv.notify_one();''', '''    // Save owns submit_mutex. Move the payload off the GPU command thread.
    req_queue.emplace([type, path = std::move(path_), data = std::move(v)]() mutable {
        path.replace_extension(GetBlobFileExtension(type));
        if (EmulatorSettings.IsPipelineCacheArchived()) {
            ASSERT_MSG(!ar_is_read_only,
                       "The archive is read-only. Did you forget to call `FinishPreload`?");
            if (!mz_zip_writer_add_mem(&zip_ar, path.string().c_str(), data.data(),
                                       data.size() * sizeof(T), MZ_DEFAULT_COMPRESSION)) {
                LOG_ERROR(Render, "Failed to add {} to the archive", path.string().c_str());
            }
        } else if (!cache_write_failed.load(std::memory_order_acquire) &&
                   !JStarsShaderCache::Store(path, std::as_bytes(std::span(data)))) {
            cache_write_failed.store(true, std::memory_order_release);
            LOG_WARNING(Render, "Shader cache write failed for {}. Continuing without new cache writes.",
                        Common::FS::PathToUTF8String(path));
        }
    });
    request_cv.notify_one();'''),
        *[(f'bool DataBase::Save(BlobType type, const std::string& name, std::vector<{width}>&& data) {{\n'
           '    if (!opened) {',
           f'bool DataBase::Save(BlobType type, const std::string& name, std::vector<{width}>&& data) {{\n'
           '    const std::scoped_lock lock{submit_mutex};\n    if (!IsAccepting()) {')
          for width in ('u8', 'u32')],
        ('''    path.replace_extension(GetBlobFileExtension(type));
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        int index{-1};
        index = mz_zip_reader_locate_file(&zip_ar, path.string().c_str(), nullptr, 0);
        if (index < 0) {
            LOG_WARNING(Render, "File {} is not found in the archive", path.string().c_str());
            return;
        }
        mz_zip_archive_file_stat stat{};
        mz_zip_reader_file_stat(&zip_ar, index, &stat);
        v.resize(stat.m_uncomp_size / sizeof(T));
        mz_zip_reader_extract_to_mem(&zip_ar, index, v.data(), stat.m_uncomp_size, 0);
    } else {
        const auto file = IOFile{path, FileAccessMode::Read};
        v.resize(file.GetSize() / sizeof(T));
        file.Read(v);
    }''',
         '''    path.replace_extension(GetBlobFileExtension(type));
    v.clear();
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        const auto name = PathToUTF8String(path);
        const int index = mz_zip_reader_locate_file(&zip_ar, name.c_str(), nullptr, 0);
        mz_zip_archive_file_stat stat{};
        if (index < 0 || !mz_zip_reader_file_stat(&zip_ar, index, &stat) ||
            stat.m_uncomp_size % sizeof(T) != 0 || stat.m_uncomp_size / sizeof(T) > v.max_size()) {
            return;
        }
        v.resize(stat.m_uncomp_size / sizeof(T));
        if (!mz_zip_reader_extract_to_mem(&zip_ar, index, v.data(), stat.m_uncomp_size, 0)) {
            v.clear();
        }
    } else {
        const auto file = IOFile{path, FileAccessMode::Read};
        if (!file.IsOpen()) {
            return;
        }
        const auto size = file.GetSize();
        if (size % sizeof(T) != 0 || size / sizeof(T) > v.max_size()) {
            return;
        }
        v.resize(size / sizeof(T));
        if (file.Read(v) != v.size()) {
            v.clear();
        }
    }'''),
        ('    const auto& ext = GetBlobFileExtension(type);',
         '    const auto ext = "." + GetBlobFileExtension(type);'),
        ('            if (std::string{file_name.data()}.ends_with(ext)) {',
         '            if (std::string_view{file_name.data()}.ends_with(ext)) {'),
        ('''                mz_zip_reader_file_stat(&zip_ar, index, &stat);
                std::vector<u8> data(stat.m_uncomp_size);
                mz_zip_reader_extract_to_mem(&zip_ar, index, data.data(), data.size(), 0);
                func(std::move(data));''',
         '''                if (!mz_zip_reader_file_stat(&zip_ar, index, &stat) ||
                    stat.m_uncomp_size > std::vector<u8>{}.max_size()) {
                    continue;
                }
                std::vector<u8> data(stat.m_uncomp_size);
                if (mz_zip_reader_extract_to_mem(&zip_ar, index, data.data(), data.size(), 0)) {
                    func(std::move(data));
                }'''),
        ('            if (file_name.path().extension().string().ends_with(ext)) {',
         '            if (file_name.path().extension() == ext) {'),
        ('''                    file.Read(data);
                    func(std::move(data));''',
         '''                    if (file.Read(data) == data.size()) {
                        func(std::move(data));
                    }'''),
        ('''    if (EmulatorSettings.IsPipelineCacheArchived()) {
        mz_zip_writer_init_from_reader(&zip_ar, cache_path.string().c_str());
        ar_is_read_only = false;
    }''',
         '''    if (opened && EmulatorSettings.IsPipelineCacheArchived() && ar_is_read_only) {
        // The existing UTF-8 path was already opened read/write.
        if (mz_zip_writer_init_from_reader_v2(&zip_ar, nullptr, MZ_ZIP_FLAG_READ_ALLOW_WRITING)) {
            ar_is_read_only = false;
        } else {
            Close();
        }
    }'''),
    ], '#include <atomic>\n' + shader_cache)

    write('tile_manager.cpp', 'src/video_core/texture_cache/tile_manager.cpp', [
        ('    pl_layout = std::move(layout);',
         '''    pl_layout = std::move(layout);
    // These single-sample detilers were created during the boot and selection
    // frames. Build the same keys before guest execution can request them.
    using AmdGpu::TileMode;
    constexpr std::pair<TileMode, u32> startup_detilers[] = {
        {TileMode::Display2DThin, 32}, {TileMode::Thin2DThin, 32},
        {TileMode::Depth2DThin64, 32}, {TileMode::Thin1DThin, 128},
        {TileMode::Thin1DThin, 64}, {TileMode::Thin1DThin, 32}, {TileMode::Thin1DThin, 16},
    };
    for (const auto& [mode, bits] : startup_detilers) {
        ImageInfo info{};
        info.tile_mode = mode;
        info.array_mode = AmdGpu::GetArrayMode(mode);
        info.num_bits = bits;
        info.num_samples = 1;
        GetTilingPipeline(info, false);
    }'''),
        ('    const auto micro_tile_mode = AmdGpu::GetMicroTileMode(info.tile_mode);',
         '''    const auto variant = (std::uint64_t(info.tile_mode) << 24) |
                         (std::uint64_t(info.num_bits) << 16) | (info.num_samples << 1) | is_tiler;
    const JStarsPipelineProfile::Creation creation{"tiling", variant};
    const auto micro_tile_mode = AmdGpu::GetMicroTileMode(info.tile_mode);''')
    ], profile)

    # The Windows vectored handler runs before C++ catch blocks. A recoverable
    # host exception must reach those blocks without closing the shader cache.
    write('signals.cpp', 'src/core/signals.cpp', [
        ('static constexpr DWORD MS_VC_EXCEPTION = 0x406D1388;',
         'static constexpr DWORD MS_VC_EXCEPTION = 0x406D1388;\n'
         'static constexpr DWORD MS_CPP_EXCEPTION = 0xE06D7363;'),
        ('    Ucontext guest_context{pExp->ContextRecord};',
         '''    if (code == MS_CPP_EXCEPTION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    Ucontext guest_context{pExp->ContextRecord};''')])

    header = (Path(__file__).parent / 'startup_loading.hpp').as_posix()
    prefix = f'''#include "{header}"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL.h>
#include "sdl_window.h"
extern Frontend::WindowSDL* g_window;
namespace Storage {{ bool IsAccepting(); }}
'''
    write('vk_pipeline_serialization.cpp',
          'src/video_core/renderer_vulkan/vk_pipeline_serialization.cpp', [
        ('namespace Vulkan {\n', '''namespace Vulkan {
namespace {
struct CachedStage {
    Program* program;
    size_t index;
    vk::ShaderModule module;
};
struct WarmupState {
    tsl::robin_map<u64, CachedStage> stages;
    JStarsStartup::PipelineStats pipeline_stats;
    unsigned stages_reused{};
    unsigned metadata_reads{};
};
thread_local WarmupState* active_warmup{};

bool LoadCachedStage(PipelineCache& cache, u64 hash, size_t stage,
                     tsl::robin_map<size_t, std::unique_ptr<Program>>& programs,
                     const Shader::Info*& info, vk::ShaderModule& module,
                     Shader::Gcn::FetchShaderData*& fetch_shader) {
    const auto found = active_warmup->stages.find(hash);
    if (found != active_warmup->stages.end()) {
        const auto& [program, index, cached_module] = found.value();
        if (index < program->modules.size() && program->modules[index].module == cached_module) {
            info = &program->info;
            auto& cached = program->modules[index];
            module = cached.module;
            if (!cached.spec.fetch_shader_data.Empty()) {
                fetch_shader = &cached.spec.fetch_shader_data;
            }
            ++active_warmup->stages_reused;
            return true;
        }
        active_warmup->stages.erase(found);
    }

    ++active_warmup->metadata_reads;
    std::vector<u8> meta;
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                      fmt::format("{:#018x}", hash), meta);
    // Version words plus the archived permutation hash and index.
    if (meta.size() < 2 * sizeof(u32) + sizeof(u64) + sizeof(size_t)) {
        return false;
    }
    Serialization::Archive archive{std::move(meta)};
    if (!cache.LoadPipelineStage(archive, stage)) {
        return false;
    }
    auto* program = programs.at(info->pgm_hash).get();
    const auto slot = std::ranges::find(program->modules, module, &Program::Module::module);
    if (slot != program->modules.end()) {
        active_warmup->stages.try_emplace(hash, CachedStage{
            program, static_cast<size_t>(slot - program->modules.begin()), module});
    }
    return true;
}
} // namespace
'''),
        ('''    std::vector<u8> meta_blob;
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                       fmt::format("{:#018x}", compute_key.value), meta_blob);
    if (meta_blob.empty()) {
        return false;
    }

    Serialization::Archive meta_ar{std::move(meta_blob)};

    if (!LoadPipelineStage(meta_ar, 0)) {''',
         '''    infos.fill(nullptr);
    modules.fill(nullptr);
    fetch_shader = nullptr;
    if (!LoadCachedStage(*this, compute_key.value, 0, program_cache, infos[0], modules[0],
                         fetch_shader)) {'''),
        ('''    for (int stage_idx = 0; stage_idx < MaxShaderStages; ++stage_idx) {''',
         '''    infos.fill(nullptr);
    modules.fill(nullptr);
    fetch_shader = nullptr;
    for (int stage_idx = 0; stage_idx < MaxShaderStages; ++stage_idx) {'''),
        ('''        std::vector<u8> meta_blob;
        Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                           fmt::format("{:#018x}", hash), meta_blob);
        if (meta_blob.empty()) {
            return false;
        }

        Serialization::Archive meta_ar{std::move(meta_blob)};

        if (!LoadPipelineStage(meta_ar, stage_idx)) {''',
         '''        if (!LoadCachedStage(*this, hash, stage_idx, program_cache, infos[stage_idx],
                             modules[stage_idx], fetch_shader)) {'''),
        ('    Storage::DataBase::Instance().Open();', '''    const auto loading_started = std::chrono::steady_clock::now();
    std::atomic<unsigned> loading_count{};
    auto* loading_window = g_window ? g_window->GetSDLWindow() : nullptr;
    const std::string previous_title = loading_window ? SDL_GetWindowTitle(loading_window) : "";
    auto last_title = loading_started - std::chrono::seconds(1);
    std::fprintf(stderr,"JSTARS_STARTUP_CACHE begin window_responsive=1 driver_cache=1\\n");
    const auto pump = [&] {
        if (!loading_window) return;
        // SDL's native message pump must stay on the window's creating thread.
        // Leave ordinary SDL input/resize events queued for the normal loop;
        // ImGui and the renderer have not finished construction yet.
        SDL_PumpEvents();
        SDL_Event event;
        if (SDL_PeepEvents(&event,1,SDL_GETEVENT,SDL_EVENT_QUIT,SDL_EVENT_QUIT)>0)
            std::quick_exit(0);
        while (SDL_PeepEvents(&event,1,SDL_GETEVENT,SDL_EVENT_WINDOW_CLOSE_REQUESTED,
                             SDL_EVENT_WINDOW_CLOSE_REQUESTED)>0)
            if (event.window.windowID == SDL_GetWindowID(loading_window)) std::quick_exit(0);
        const auto now = std::chrono::steady_clock::now();
        if (now-last_title >= std::chrono::milliseconds(100)) {
            const auto title = previous_title + " | Loading shader cache (" +
                               std::to_string(loading_count.load(std::memory_order_relaxed)) + ")";
            SDL_SetWindowTitle(loading_window,title.c_str());
            last_title = now;
        }
    };
    WarmupState warmup;
    try {
      JStarsStartup::Load([&] {
    struct WarmupContext {
        explicit WarmupContext(WarmupState& state) {
            active_warmup = &state;
            JStarsStartup::active_stats = &state.pipeline_stats;
        }
        ~WarmupContext() {
            JStarsStartup::active_stats = nullptr;
            active_warmup = nullptr;
        }
    } context{warmup};
    Storage::DataBase::Instance().Open();'''),
        ('            ++num_total_pipelines;', '''            ++num_total_pipelines;
            loading_count.store(num_total_pipelines,std::memory_order_relaxed);
            if (data.size() < 2 * sizeof(u32)) {
                return;
            }'''),
        ('''    Storage::DataBase::Instance().FinishPreload();
}

void PipelineCache::Sync()''', '''    Storage::DataBase::Instance().FinishPreload();
      }, pump);
    } catch (...) {
        if (loading_window) SDL_SetWindowTitle(loading_window,previous_title.c_str());
        throw;
    }
    if (loading_window) SDL_SetWindowTitle(loading_window,previous_title.c_str());
    warmup.pipeline_stats.Report();
    std::fprintf(stderr, "JSTARS_STARTUP_SHADER_META reads=%u reused=%u\\n",
                 warmup.metadata_reads, warmup.stages_reused);
    std::fprintf(stderr,"JSTARS_STARTUP_CACHE end pipelines=%u seconds=%.3f\\n",
        loading_count.load(std::memory_order_relaxed),
        std::chrono::duration<double>(std::chrono::steady_clock::now()-loading_started).count());
}

void PipelineCache::Sync()'''),
        ('void PipelineCache::Sync() {\n    Storage::DataBase::Instance().Close();',
         '''void PipelineCache::Sync() {
    if (EmulatorSettings.IsPipelineCacheEnabled() && pipeline_cache) {
        JStarsDriverCache::Save(instance, *pipeline_cache);
    }''')], driver_cache + feedback + prefix)
    return evidence
