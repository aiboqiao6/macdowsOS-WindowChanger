#pragma once
#include <atlbase.h>
#include <wincodec.h>
#include <filesystem>
#include <string>
#include <vector>

// Local, unpacked WMS skins. Generate two private resources for the same
// skin directory. Nothing in the installed archive or the original BMPs is
// edited. The color map identifies artwork, never the location of a lamp.
namespace macdows {
class WmsMappedArt final {
    using Path = std::filesystem::path;
    struct Raster {
        UINT width{}, height{};
        std::vector<DWORD> pixels;
        bool load(IWICImagingFactory *factory, const Path &file) {
            ATL::CComPtr<IWICBitmapDecoder> decoder;
            ATL::CComPtr<IWICBitmapFrameDecode> frame;
            ATL::CComPtr<IWICFormatConverter> convert;
            if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                                          WICDecodeMetadataCacheOnLoad, &decoder)) ||
                FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || !width || !height ||
                UINT64(width) * height > 16 * 1024 * 1024 || FAILED(factory->CreateFormatConverter(&convert)) ||
                FAILED(convert->Initialize(frame, GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0,
                                           WICBitmapPaletteTypeCustom)))
                return false;
            pixels.resize(size_t(width) * height);
            if (FAILED(convert->CopyPixels(nullptr, width * 4, UINT(pixels.size() * 4),
                                           reinterpret_cast<BYTE *>(pixels.data()))))
                return false;
            for (auto &p : pixels)
                p &= 0xffffff;
            return true;
        }
        bool write(const Path &file) const {
            const DWORD bytes = DWORD(pixels.size() * sizeof(DWORD));
            constexpr DWORD offset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
            const BITMAPFILEHEADER bmp{0x4d42, offset + bytes, 0, 0, offset};
            const BITMAPINFOHEADER info{sizeof(BITMAPINFOHEADER), LONG(width), -LONG(height), 1, 32, BI_RGB, bytes};
            auto h =
                CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                return false;
            auto append = [h](const void *data, DWORD length) {
                DWORD actual{};
                return WriteFile(h, data, length, &actual, nullptr) && actual == length;
            };
            const bool ok = append(&bmp, sizeof bmp) && append(&info, sizeof info) && append(pixels.data(), bytes);
            CloseHandle(h);
            if (!ok)
                DeleteFileW(file.c_str());
            return ok;
        }
    };
    Path savedMap, savedArt;
    static bool leaf(const Path &path) {
        return !path.empty() && path == path.filename() && !_wcsicmp(path.extension().c_str(), L".bmp") &&
               path.native().find(L':') == std::wstring::npos;
    }

  public:
    static constexpr DWORD absent = 0xffffffff;
    std::wstring oldMap, oldArt, cleanMap, cleanArt;
    DWORD closeColor{absent}, minimizeColor{absent}, unused{absent};
    WmsMappedArt() = default;
    WmsMappedArt(const WmsMappedArt &) = delete;
    WmsMappedArt &operator=(const WmsMappedArt &) = delete;
    ~WmsMappedArt() {
        if (!savedArt.empty())
            DeleteFileW(savedArt.c_str());
        if (!savedMap.empty())
            DeleteFileW(savedMap.c_str());
    }

    // Use a host-owned scratch directory containing this view's local WMS
    // and BMP files. Inputs are 0xRRGGBB values declared by that skin.
    bool prepare(const Path &folder, const Path &mapping, const Path &normal, DWORD neutral, DWORD close,
                 DWORD minimize = absent) {
        if (!savedMap.empty() || !folder.is_absolute() || !leaf(mapping) || !leaf(normal) || close == neutral ||
            close == minimize || minimize == neutral || neutral > 0xffffff || close > 0xffffff ||
            (minimize != absent && minimize > 0xffffff))
            return false;
        ATL::CComPtr<IWICImagingFactory> factory;
        Raster mask, face;
        if (FAILED(factory.CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER)) ||
            !mask.load(factory, folder / mapping) || !face.load(factory, folder / normal) || mask.width != face.width ||
            mask.height != face.height)
            return false;
        bool sawClose{}, sawMin{}, sawBlank{};
        auto selected = [&](DWORD p) { return p == close || p == minimize; };
        // Extend the neighboring skin tone over each color-keyed run.
        // Only pixels explicitly belonging to a retired command can change.
        for (size_t row = 0; row < mask.pixels.size(); row += mask.width) {
            const size_t end = row + mask.width;
            for (size_t i = row; i < end;) {
                if (!selected(mask.pixels[i])) {
                    sawBlank |= mask.pixels[i++] == neutral;
                    continue;
                }
                size_t first = i;
                do {
                    sawClose |= mask.pixels[i] == close;
                    sawMin |= mask.pixels[i] == minimize;
                    ++i;
                } while (i < end && selected(mask.pixels[i]));
                const auto plain = [&](size_t k) { return mask.pixels[k] == neutral && face.pixels[k] != neutral; };
                size_t left = first, right = i;
                while (left > row && !plain(left - 1))
                    --left;
                while (right < end && !plain(right))
                    ++right;
                if (left == row && right == end)
                    return false;
                const DWORD rgb = left == row ? face.pixels[right] : face.pixels[left - 1];
                for (size_t k = first; k < i; ++k)
                    face.pixels[k] = rgb;
            }
        }
        if (!sawBlank || !sawClose || (minimize != absent && !sawMin))
            return false;
        for (auto &p : mask.pixels)
            if (selected(p))
                p = neutral;
        GUID token{};
        wchar_t guid[40]{};
        if (FAILED(CoCreateGuid(&token)) || !StringFromGUID2(token, guid, 40))
            return false;
        const auto stem = std::wstring(L"wc-") + guid;
        cleanMap = stem + L"-map.bmp";
        cleanArt = stem + L"-face.bmp";
        oldMap = mapping.native();
        oldArt = normal.native();
        auto mapFile = folder / cleanMap, artFile = folder / cleanArt;
        if (!mask.write(mapFile))
            return false;
        savedMap.swap(mapFile);
        if (!face.write(artFile))
            return false;
        savedArt.swap(artFile);
        closeColor = close;
        minimizeColor = minimize;
        unused = neutral;
        return true;
    }
};
} // namespace macdows
