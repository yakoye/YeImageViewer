#pragma once

#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>
#include "FileAssociationManager.h"
#include "FileAssociationNaming.h"

// 改名迁移（2026-11-30，YeImageViewer → Huabang ImageViewer）。
//
// 1. exe 旁的设置文件：YeImageViewer.db → huabang-imageviewer.db，取色偏好同理。
//    只在新文件还不存在、旧文件存在时改名，老用户的设置、编辑器、旋转记录都在 db 里一起带过来。
// 2. 文件关联：旧版注册过的扩展名按新名字重新注册（新 ProgID、新 exe、新缩略图 DLL 路径，CLSID 不变），
//    再清掉旧的 Applications\YeImageViewer.exe、RegisteredApplications 里的 YeImageViewer、Software\YeImageViewer。
//    **旧 ProgID（YeImageViewer.ImageFile.*）不删，只把打开命令改指新 exe**：用户在 Windows 10/11 里选过
//    「默认用 YeImageViewer 打开」时，系统记的 UserChoice 指着旧 ProgID，而 UserChoice 程序没法改写——
//    删了旧 ProgID，这些人的默认程序会直接失效。留着它、改成打开新 exe，用户无感。
//    只在 Software\YeImageViewer 还在时做一次，做完删掉它，之后启动不再碰注册表。
namespace LegacyRegistration {

inline constexpr wchar_t LEGACY_SETTINGS_FILE[] = L"YeImageViewer.db";
inline constexpr wchar_t LEGACY_PICKER_FILE[] = L"YeImageViewer.color-picker.ini";
inline constexpr wchar_t SETTINGS_FILE[] = L"huabang-imageviewer.db";
inline constexpr wchar_t PICKER_FILE[] = L"huabang-imageviewer.color-picker.ini";
inline constexpr wchar_t LEGACY_ROOT_KEY[] = L"Software\\YeImageViewer";
inline constexpr wchar_t LEGACY_ASSOCIATIONS_KEY[] = L"Software\\YeImageViewer\\Capabilities\\FileAssociations";
inline constexpr wchar_t LEGACY_APPLICATION_KEY[] = L"Software\\Classes\\Applications\\YeImageViewer.exe";
inline constexpr wchar_t LEGACY_REGISTERED_NAME[] = L"YeImageViewer";

inline std::wstring legacyProgId(std::wstring_view extension) {
    return L"YeImageViewer.ImageFile." + FileAssociationNaming::NormalizeExtension(extension);
}

// 返回实际搬了几个文件。新文件已存在时什么都不做（新版已经在用了，不能拿旧的覆盖）。
inline int migrateSettingFiles(const std::filesystem::path& directory) {
    int moved = 0;
    for (const auto& [from, to] : { std::pair{ LEGACY_SETTINGS_FILE, SETTINGS_FILE }, std::pair{ LEGACY_PICKER_FILE, PICKER_FILE } }) {
        std::error_code error;
        const auto source = directory / from, target = directory / to;
        if (std::filesystem::exists(target, error) || !std::filesystem::is_regular_file(source, error)) continue;
        if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) ++moved;
    }
    return moved;
}

inline bool keyExists(HKEY root, const std::wstring& subKey) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

inline std::wstring readDefault(HKEY root, const std::wstring& subKey) {
    wchar_t value[512]{}; DWORD bytes = sizeof(value);
    if (RegGetValueW(root, subKey.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS) return {};
    return value;
}

inline bool writeString(HKEY root, const std::wstring& subKey, const wchar_t* name, const std::wstring& value) {
    return RegSetKeyValueW(root, subKey.c_str(), name, REG_SZ, value.c_str(),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

inline std::vector<std::wstring> legacyExtensions() {
    std::vector<std::wstring> extensions;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, LEGACY_ASSOCIATIONS_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS) return extensions;
    for (DWORD index = 0;; ++index) {
        wchar_t name[256]{}; DWORD length = static_cast<DWORD>(std::size(name));
        const LONG result = RegEnumValueW(key, index, name, &length, nullptr, nullptr, nullptr, nullptr);
        if (result != ERROR_SUCCESS) break;
        const auto normalized = FileAssociationNaming::NormalizeExtension(name);
        if (!normalized.empty()) extensions.push_back(normalized);
    }
    RegCloseKey(key);
    return extensions;
}

struct Result {
    bool ran = false;            // 有旧注册、做了迁移
    int extensions = 0;          // 重新注册的扩展名数
    bool associationsOk = true;  // 新名字注册是否全部成功
};

// 旧注册里记的 exe 所在目录（从 Applications\YeImageViewer.exe 或任一旧 ProgID 的打开命令里取引号里的路径）
inline std::filesystem::path legacyExecutableDirectory(const std::vector<std::wstring>& extensions) {
    std::vector<std::wstring> keys{ std::wstring(LEGACY_APPLICATION_KEY) + L"\\shell\\open\\command" };
    for (const auto& extension : extensions) keys.push_back(L"Software\\Classes\\" + legacyProgId(extension) + L"\\shell\\open\\command");
    for (const auto& key : keys) {
        const auto command = readDefault(HKEY_CURRENT_USER, key);
        if (command.size() > 2 && command.front() == L'"') {
            const auto end = command.find(L'"', 1);
            if (end != std::wstring::npos) return std::filesystem::path(command.substr(1, end - 1)).parent_path();
        }
    }
    return {};
}

inline bool sameDirectory(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code error;
    if (a.empty() || b.empty()) return false;
    if (std::filesystem::equivalent(a, b, error)) return true;
    return _wcsicmp(a.lexically_normal().c_str(), b.lexically_normal().c_str()) == 0;
}

// 只在「新 exe 放在旧 exe 原来那个目录」时迁移——也就是用户就地升级（copy-to-release.bat 就是这么换的）。
// 别的位置运行的副本（测试在临时目录跑的、U 盘上另放的）不碰注册表：否则跑一次测试，
// 用户机器上的关联就全指到一个马上会被删掉的临时 exe 上。
// anyDirectory=true 只给安装脚本用（--migrate-legacy-registration）：installLocal.ps1 把新版装进新目录，
// 用户明确在「安装」，旧关联就该搬到这份新装的 exe 上。
inline Result migrateRegistry(const std::wstring& appPath = FileAssociationManager::currentAppPath(), bool anyDirectory = false) {
    Result result;
    if (!keyExists(HKEY_CURRENT_USER, LEGACY_ROOT_KEY)) return result;
    const auto extensions = legacyExtensions();
    if (!anyDirectory && !sameDirectory(legacyExecutableDirectory(extensions), std::filesystem::path(appPath).parent_path())) return result;
    result.ran = true;
    result.extensions = static_cast<int>(extensions.size());
    const std::wstring command = L"\"" + appPath + L"\" \"%1\"";

    for (const auto& extension : extensions) {
        const auto oldProgId = legacyProgId(extension);
        const auto oldProgIdKey = L"Software\\Classes\\" + oldProgId;
        // 旧 ProgID 留着给 UserChoice 用，打开命令改指新 exe
        if (keyExists(HKEY_CURRENT_USER, oldProgIdKey)) {
            writeString(HKEY_CURRENT_USER, oldProgIdKey + L"\\shell\\open\\command", nullptr, command);
            writeString(HKEY_CURRENT_USER, oldProgIdKey, nullptr, FileAssociationNaming::BuildTypeName(extension));
        }
        // 扩展名默认值原先指旧 ProgID 的，清掉让下面按新名字写；「打开方式」列表里的旧条目删掉，免得出现两个本程序
        const auto extensionKey = FileAssociationNaming::BuildExtensionKey(extension);
        if (readDefault(HKEY_CURRENT_USER, extensionKey) == oldProgId)
            RegDeleteKeyValueW(HKEY_CURRENT_USER, extensionKey.c_str(), nullptr);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, FileAssociationNaming::BuildOpenWithProgidsKey(extension).c_str(), oldProgId.c_str());
    }

    if (!extensions.empty()) {
        FileAssociationManager manager(appPath);
        const auto registered = manager.ManageFileAssociations(extensions, {});
        result.associationsOk = registered.associationSucceeded;
    }

    RegDeleteTreeW(HKEY_CURRENT_USER, LEGACY_APPLICATION_KEY);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", LEGACY_REGISTERED_NAME);
    // 新名字没注册成功就先留着旧标记，下次启动再试
    if (result.associationsOk) RegDeleteTreeW(HKEY_CURRENT_USER, LEGACY_ROOT_KEY);
    return result;
}

}
