#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

// sal.h defines __valid away, so libstdc++ comes first
#include <DirectXTex.h>

namespace {

using Clock = std::chrono::steady_clock;

double msSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

bool hasCheckedFormat(DXGI_FORMAT format)
{
    switch (format) {
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC2_TYPELESS:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC3_TYPELESS:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
    case DXGI_FORMAT_BC7_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R32G32B32A32_UINT:
    case DXGI_FORMAT_R32G32B32A32_SINT:
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_UINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UINT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UINT:
    case DXGI_FORMAT_R8G8B8A8_SNORM:
    case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return true;
    default:
        return false;
    }
}

// Top mip of the texture as RGBA8
bool decodeTop(const DirectX::ScratchImage& dds, DirectX::ScratchImage& out)
{
    const DirectX::Image& top = *dds.GetImage(0, 0, 0);
    if (DirectX::IsCompressed(top.format))
        return SUCCEEDED(DirectX::Decompress(top, DXGI_FORMAT_R8G8B8A8_UNORM, out));
    return SUCCEEDED(DirectX::Convert(
        top, DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, out));
}

// CountAlphaValues.hlsl
std::array<uint64_t, 4> countValues(const DirectX::Image& img)
{
    std::array<uint64_t, 4> counts {};
    for (size_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.pixels + (y * img.rowPitch);
        for (size_t x = 0; x < img.width; ++x) {
            const uint8_t* px = row + (x * 4);
            counts[0] += px[0] >= 4;
            counts[1] += px[1] >= 4;
            counts[2] += px[2] >= 4;
            counts[3] += px[3] > 254;
        }
    }
    return counts;
}

// ParallaxToCM.hlsl
void heightToAlpha(DirectX::Image& img)
{
    for (size_t y = 0; y < img.height; ++y) {
        uint8_t* row = img.pixels + (y * img.rowPitch);
        for (size_t x = 0; x < img.width; ++x) {
            uint8_t* px = row + (x * 4);
            px[3] = px[0];
            px[0] = px[1] = px[2] = 0;
        }
    }
}

struct Stage {
    std::atomic<uint64_t> micros { 0 };

    void add(double ms) { micros += static_cast<uint64_t>(ms * 1000.0); }
    [[nodiscard]] double ms() const { return static_cast<double>(micros.load()) / 1000.0; }
};

std::vector<std::filesystem::path> readList(const char* file)
{
    std::vector<std::filesystem::path> paths;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);)
        if (!line.empty())
            paths.emplace_back(line);
    return paths;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: texbench classify|generate LISTFILE\n");
        return 2;
    }
    const std::string mode = argv[1];
    const auto paths = readList(argv[2]);

    Stage load;
    Stage decode;
    Stage kernel;
    Stage mips;
    Stage compress;
    std::atomic<size_t> processed { 0 };
    std::atomic<size_t> skipped { 0 };
    std::atomic<uint64_t> pixels { 0 };
    std::atomic<uint64_t> countSum { 0 };
    std::mutex sizesMutex;
    std::vector<size_t> widths;

    const auto wall = Clock::now();
#pragma omp parallel for schedule(dynamic, 1)
    for (size_t i = 0; i < paths.size(); ++i) {
        const auto& path = paths[i];
        auto t = Clock::now();

        DirectX::TexMetadata meta {};
        if (FAILED(DirectX::GetMetadataFromDDSFile(path.wstring().c_str(), DirectX::DDS_FLAGS_NONE, meta))) {
            ++skipped;
            continue;
        }
        if (mode == "classify"
            && (meta.GetAlphaMode() == DirectX::TEX_ALPHA_MODE_OPAQUE || !hasCheckedFormat(meta.format))) {
            ++skipped;
            continue;
        }

        DirectX::ScratchImage dds;
        if (FAILED(DirectX::LoadFromDDSFile(path.wstring().c_str(), DirectX::DDS_FLAGS_NONE, nullptr, dds))) {
            ++skipped;
            continue;
        }
        load.add(msSince(t));

        t = Clock::now();
        DirectX::ScratchImage rgba;
        if (!decodeTop(dds, rgba)) {
            ++skipped;
            continue;
        }
        decode.add(msSince(t));

        DirectX::Image& top = *const_cast<DirectX::Image*>(rgba.GetImage(0, 0, 0));
        pixels += top.width * top.height;
        {
            const std::scoped_lock lock(sizesMutex);
            widths.push_back(top.width);
        }

        if (mode == "classify") {
            t = Clock::now();
            const auto counts = countValues(top);
            kernel.add(msSince(t));
            countSum += counts[0] + counts[1] + counts[2] + counts[3];
        } else {
            t = Clock::now();
            heightToAlpha(top);
            kernel.add(msSince(t));

            t = Clock::now();
            DirectX::ScratchImage mipped;
            if (FAILED(DirectX::GenerateMipMaps(top, DirectX::TEX_FILTER_BOX, 0, mipped))) {
                ++skipped;
                continue;
            }
            mips.add(msSince(t));

            t = Clock::now();
            DirectX::ScratchImage compressed;
            if (FAILED(DirectX::Compress(mipped.GetImages(),
                                         mipped.GetImageCount(),
                                         mipped.GetMetadata(),
                                         DXGI_FORMAT_BC3_UNORM,
                                         DirectX::TEX_COMPRESS_DEFAULT,
                                         1,
                                         compressed))) {
                ++skipped;
                continue;
            }
            compress.add(msSince(t));
        }
        ++processed;
    }
    const double wallMs = msSince(wall);

    std::sort(widths.begin(), widths.end());
    const size_t n = processed.load();
    std::printf("mode %s: %zu processed, %zu skipped, %.1f Mpx\n",
                mode.c_str(),
                n,
                skipped.load(),
                static_cast<double>(pixels.load()) / 1e6);
    if (!widths.empty())
        std::printf("width min %zu median %zu max %zu\n", widths.front(), widths[widths.size() / 2], widths.back());
    std::printf("wall %.0f ms (count checksum %llu)\n", wallMs, static_cast<unsigned long long>(countSum.load()));
    const auto per = [n](const char* name, const Stage& s) {
        std::printf("  %-9s total %9.0f ms  per texture %7.2f ms\n", name, s.ms(), n ? s.ms() / n : 0.0);
    };
    per("load", load);
    per("decode", decode);
    per("kernel", kernel);
    if (mode != "classify") {
        per("mips", mips);
        per("compress", compress);
    }
    return 0;
}
