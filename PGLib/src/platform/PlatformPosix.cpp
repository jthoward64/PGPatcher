#include "util/Platform.hpp"

#include <NifFile.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

constexpr char32_t replacementChar = 0xFFFD;
constexpr char32_t maxCodePoint = 0x10FFFF;

// Windows-1252 bytes 0x80 to 0x9F; the five it leaves undefined map to the same code point
constexpr std::array<char32_t, 32> windows1252High
    = { 0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178 };

std::wstring utf8ToWide(std::string_view str)
{
    std::wstring out;
    out.reserve(str.size());
    for (std::size_t i = 0; i < str.size();) {
        const auto lead = static_cast<unsigned char>(str[i]);
        std::size_t length = 0;
        char32_t codePoint = 0;
        if (lead < 0x80) {
            length = 1;
            codePoint = lead;
        } else if ((lead & 0xE0U) == 0xC0) {
            length = 2;
            codePoint = lead & 0x1FU;
        } else if ((lead & 0xF0U) == 0xE0) {
            length = 3;
            codePoint = lead & 0x0FU;
        } else if ((lead & 0xF8U) == 0xF0) {
            length = 4;
            codePoint = lead & 0x07U;
        } else {
            out.push_back(static_cast<wchar_t>(replacementChar));
            ++i;
            continue;
        }

        bool isValid = i + length <= str.size();
        for (std::size_t k = 1; isValid && k < length; ++k) {
            const auto next = static_cast<unsigned char>(str[i + k]);
            isValid = (next & 0xC0U) == 0x80;
            codePoint = (codePoint << 6U) | (next & 0x3FU);
        }
        if (!isValid || codePoint > maxCodePoint) {
            out.push_back(static_cast<wchar_t>(replacementChar));
            ++i;
            continue;
        }

        out.push_back(static_cast<wchar_t>(codePoint));
        i += length;
    }
    return out;
}

std::string wideToUTF8(std::wstring_view str)
{
    std::string out;
    out.reserve(str.size());
    for (const wchar_t ch : str) {
        auto codePoint = static_cast<char32_t>(ch);
        if (codePoint > maxCodePoint)
            codePoint = replacementChar;

        if (codePoint < 0x80) {
            out.push_back(static_cast<char>(codePoint));
        } else if (codePoint < 0x800) {
            out.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else if (codePoint < 0x10000) {
            out.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
    }
    return out;
}

wchar_t byteToWide(unsigned codePage,
                   unsigned char byte)
{
    if (byte < 0x80)
        return static_cast<wchar_t>(byte);
    if (codePage == Platform::codePageWindows1252) {
        if (byte < 0xA0)
            return static_cast<wchar_t>(windows1252High.at(byte - 0x80U));
        return static_cast<wchar_t>(byte);
    }
    return static_cast<wchar_t>(replacementChar);
}

std::optional<char> wideToByte(unsigned codePage,
                               wchar_t ch)
{
    const auto codePoint = static_cast<char32_t>(ch);
    if (codePoint < 0x80)
        return static_cast<char>(codePoint);
    if (codePage != Platform::codePageWindows1252)
        return std::nullopt;
    if (codePoint >= 0xA0 && codePoint <= 0xFF)
        return static_cast<char>(codePoint);
    for (std::size_t i = 0; i < windows1252High.size(); ++i)
        if (windows1252High.at(i) == codePoint)
            return static_cast<char>(0x80U + i);
    return std::nullopt;
}

bool matchesOneGlob(std::wstring_view str,
                    std::wstring_view glob)
{
    const auto fold = [](wchar_t ch) { return std::towlower(static_cast<wint_t>(ch)); };

    std::size_t s = 0;
    std::size_t g = 0;
    std::size_t starGlob = std::wstring_view::npos;
    std::size_t starStr = 0;
    while (s < str.size()) {
        if (g < glob.size() && (glob[g] == L'?' || fold(glob[g]) == fold(str[s]))) {
            ++s;
            ++g;
        } else if (g < glob.size() && glob[g] == L'*') {
            starGlob = g++;
            starStr = s;
        } else if (starGlob != std::wstring_view::npos) {
            g = starGlob + 1;
            s = ++starStr;
        } else {
            return false;
        }
    }
    while (g < glob.size() && glob[g] == L'*')
        ++g;
    return g == glob.size();
}

} // namespace

namespace Platform {

std::wstring toWide(unsigned codePage,
                    std::string_view str)
{
    if (codePage == codePageUTF8)
        return utf8ToWide(str);

    std::wstring out;
    out.reserve(str.size());
    for (const char ch : str)
        out.push_back(byteToWide(codePage, static_cast<unsigned char>(ch)));
    return out;
}

std::string fromWide(unsigned codePage,
                     std::wstring_view str)
{
    if (codePage == codePageUTF8)
        return wideToUTF8(str);

    std::string out;
    out.reserve(str.size());
    for (const wchar_t ch : str)
        if (const auto byte = wideToByte(codePage, ch))
            out.push_back(*byte);
    return out;
}

bool matchesGlob(const wchar_t* str,
                 const wchar_t* glob)
{
    std::wstring_view rest = glob;
    while (true) {
        const auto separator = rest.find(L';');
        if (matchesOneGlob(str, rest.substr(0, separator)))
            return true;
        if (separator == std::wstring_view::npos)
            return false;
        rest.remove_prefix(separator + 1);
    }
}

std::vector<FileUtil::DirectoryEntry> listDirectory(const std::filesystem::path& directory,
                                                    bool shouldSkipPermissionDenied)
{
    std::vector<FileUtil::DirectoryEntry> entries;

    std::error_code ec;
    std::filesystem::directory_iterator it(directory, ec);
    if (ec) {
        if (ec == std::errc::permission_denied && shouldSkipPermissionDenied)
            return entries;
        throw std::filesystem::filesystem_error("Unable to list directory", directory, ec);
    }

    for (; it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (ec)
            throw std::filesystem::filesystem_error("Unable to list directory", directory, ec);

        const auto& path = it->path();
        FileUtil::DirectoryEntry entry;
        entry.name = path.filename().wstring();
        entry.isHidden = entry.name.starts_with(L'.'); // as Wine reports them

        std::error_code entryEc;
        entry.isLink = it->is_symlink(entryEc);

        // Type, size and write time are those of a link's target, as on Windows
        entryEc.clear();
        const auto status = it->status(entryEc);
        entry.isDirectory = std::filesystem::is_directory(status);
        entry.isRegularFile = std::filesystem::is_regular_file(status);

        entryEc.clear();
        entry.mtime = std::filesystem::last_write_time(path, entryEc).time_since_epoch().count();

        entryEc.clear();
        const auto size = entry.isDirectory ? 0 : std::filesystem::file_size(path, entryEc);
        entry.size = entryEc ? 0 : size;

        entries.push_back(std::move(entry));
    }

    return entries;
}

std::optional<DirectoryLister> onDiskLister(const std::filesystem::path& /*folder*/) { return std::nullopt; }

std::filesystem::path knownFolder(KnownFolder /*folder*/) { return { }; }

std::wstring registryString(RegistryRoot /*root*/,
                            const std::wstring& /*key*/,
                            const std::wstring& /*value*/)
{
    return { };
}

std::filesystem::path loadedModuleFolder(const std::wstring& /*moduleName*/) { return { }; }

bool loadNIF(nifly::NifFile& nif,
             std::istream& stream)
{
    nif.Load(stream);
    return true;
}

std::wstring errorMessage(std::int32_t hr) { return std::format(L"HRESULT 0x{:08X}", static_cast<std::uint32_t>(hr)); }

bool isFileReadError(std::int32_t /*hr*/) { return false; }

} // namespace Platform
