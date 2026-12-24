#include <shellapi.h>
#include <ArchiveXL/support/red4ext/ArchiveXL.hpp>
#include <TweakXL/support/red4ext/TweakXL.hpp>
#include <App/Settings.h>
#include <RED4ext/LaunchParameters.hpp>
#include <BuildInfo.h>

#include "RED4ext/Api/v1/EMainReason.hpp"

std::filesystem::path GCyberpunkMpLocation;

EXTERN_C IMAGE_DOS_HEADER __ImageBase;

void Initialize()
{
    namespace fs = std::filesystem;

    constexpr auto pathLength = MAX_PATH + 1;
    std::string filename;
    do
    {
        filename.resize(filename.size() + pathLength, '\0');

        const auto length = GetModuleFileName((HINSTANCE)&__ImageBase, filename.data(), static_cast<uint32_t>(filename.size()));
        if (length > 0)
        {
            filename.resize(length);
        }
    } while (GetLastError() == ERROR_INSUFFICIENT_BUFFER);

    fs::path path = filename;
    if (is_symlink(path))
    {
        path = read_symlink(path);
    }

    GCyberpunkMpLocation = path.parent_path();
}

#include "App/Application.h"
#include "App/World/NetworkWorldSystem.h"

// The game version this build is matched to. Bump when the mod is verified on a newer patch.
//
// The loader hands over the exe's product version in three parts, and the game's own name for
// a patch runs the last two together: 2.31 arrives as 2.3.1, 2.5 as 2.5.0, 2.51 as 2.5.1. The
// third part was never compared, so 2.5 and 2.51 looked like the same game here - and they are
// not: 2.51 was rebuilt with a quarter fewer functions, and the SDK this is compiled against
// carries 2.51's structures.
constexpr uint8_t kSupportedGameMajor = 2;
constexpr uint16_t kSupportedGameMinor = 5;
constexpr uint32_t kSupportedGamePatch = 1;

RED4EXT_C_EXPORT bool Main(RED4ext::v1::PluginHandle aHandle, RED4ext::v1::EMainReason aReason, const RED4ext::v1::Sdk* aSdk)
{

    switch (aReason)
    {
    case RED4ext::v1::EMainReason::Load:
    {
        // Report the game version, and say plainly when it isn't one we've tested.
        // Without this, an unsupported patch shows up as a wall of script validation
        // errors ("Missing native function ...", "declared base class ... different
        // than current one ...") that give no hint the game version is the problem.
        // Warn rather than refuse: a later patch may well work, and blocking it would
        // be presumptuous.
        if (aSdk->runtime)
        {
            const auto& v = *aSdk->runtime;
            // Printed the way the game names its patches, so the log reads 2.51 and not 2.5.1.
            aSdk->logger->InfoF(aHandle, "Game version %u.%u%u", static_cast<uint32_t>(v.major),
                                static_cast<uint32_t>(v.minor), static_cast<uint32_t>(v.patch));

            if (v.major != kSupportedGameMajor || v.minor != kSupportedGameMinor || v.patch != kSupportedGamePatch)
            {
                aSdk->logger->WarnF(aHandle,
                                    "CyberpunkMP is matched to game %u.%u%u - you are on %u.%u%u. "
                                    "If the game refuses to start with script validation errors, "
                                    "this mismatch is the likely cause.",
                                    static_cast<uint32_t>(kSupportedGameMajor), static_cast<uint32_t>(kSupportedGameMinor),
                                    kSupportedGamePatch, static_cast<uint32_t>(v.major), static_cast<uint32_t>(v.minor),
                                    static_cast<uint32_t>(v.patch));
            }
        }

        Initialize();

        // FIRST, before anything in the load can fault. From plugin load through script compile
        // and the first frames, a crash used to leave nothing but "[Boot] logger up" - the 2.5
        // first-light crashes all died in that window - and this used to be installed AFTER
        // Bootstrap, so the window it was written for stayed open: the 2026-11-08 startup access
        // violation died ~300 ms after that line with nothing recorded. Report-only, so it also
        // runs on a session that turns out to be offline (Settings are not loaded yet to tell),
        // and it needs nothing Bootstrap builds.
        // Atlas: intermittent-startup-crash-cyberpunkmp-dll-access-violates-i.
        InstallCrashReporter();

        App::GApplication = MakeUnique<App::Application>(aHandle, aSdk);
        App::GApplication->Bootstrap();

        const auto scriptPath = GCyberpunkMpLocation / TP_REDSCRIPT_LOCATION;

        // Name the directory BEFORE canonical() throws on it. GCyberpunkMpLocation follows a
        // symlink to its target (see the module-path block above), so a leftover DevInstall
        // symlink points it into the build output tree - which has no assets/redscript (that
        // directory holds a web bundle). canonical() then throws std::filesystem_error, Main
        // returns via the exception, and RED4ext reports only "cannot find <path> ... did not
        // initialize properly, unloading" - the game runs VANILLA and it looks like a
        // regression. One line here turns an evening of diagnosis into a log line.
        // See atlas:a-dev-symlink-silently-beats-every-installed-test-build.
        std::error_code scriptEc;
        if (!std::filesystem::exists(scriptPath, scriptEc))
        {
            aSdk->logger->ErrorF(aHandle,
                                 "CyberpunkMP cannot find its redscript at '%s' - the mod will NOT load. "
                                 "This usually means CyberpunkMP.dll is a DevInstall symlink pointing at a "
                                 "build tree that has no assets/redscript. Remove the dev link, or install "
                                 "the shipped build (launcher: Tools > Test builds > Restore).",
                                 scriptPath.string().c_str());
        }

        // Stored, not .c_str()'d off a temporary: canonical() returns a temporary fs::path, so
        // taking its c_str() here and using it in the next statement read freed memory (UB that
        // happened to work). The path must outlive the Add() call.
        const auto scriptLocation = canonical(scriptPath);
        aSdk->scripts->Add(aHandle, scriptLocation.c_str());

        ArchiveXL::RegisterArchives(canonical(GCyberpunkMpLocation / TP_ARCHIVES_LOCATION));
        TweakXL::RegisterTweaks(canonical(GCyberpunkMpLocation / TP_TWEAKS_LOCATION));

        const auto inputLoaderModule = LoadLibrary("input_loader");
        void(*pInputLoaderAdd)(RED4ext::v1::PluginHandle, const wchar_t*);
        if (inputLoaderModule != nullptr && (pInputLoaderAdd = reinterpret_cast<decltype(pInputLoaderAdd)>(GetProcAddress(inputLoaderModule, "Add"))))
        {
            // Stored, not .c_str()'d off a temporary - same UB as scriptLocation above.
            const auto inputPath = canonical(GCyberpunkMpLocation / TP_INPUTS_LOCATION);
            pInputLoaderAdd(aHandle, inputPath.c_str());
        }
        else
        {
            const auto message =
                L"The following CyperpunkMP requirements were not met:\n\n* Input Loader v0.2.0\nPlease ensure the mods "
                L"above are installed/up-to-date.";
            MessageBoxW(nullptr, message, L"CyperpunkMP requirements could not be found", MB_SYSTEMMODAL | MB_ICONERROR);
            return false;
        }

        for (auto& mod : Settings::Get().mods)
        {
            aSdk->scripts->Add(aHandle, mod.wstring().c_str());
            ArchiveXL::RegisterArchives(mod);
            TweakXL::RegisterTweaks(mod);
            pInputLoaderAdd(aHandle, mod.wstring().c_str());
        }

        break;
    }
    case RED4ext::v1::EMainReason::Unload:
    {
        if (Settings::IsDisabled())
            return false;

        App::GApplication->Shutdown();
        App::GApplication = nullptr;
        break;
    }
    }

    return true;
}

RED4EXT_C_EXPORT void Query(RED4ext::v1::PluginInfo* aInfo)
{
    aInfo->name = L"CyberpunkMP";
    aInfo->author = L"Tilted Phoques SRL";

    // Stamped from the release at ship time (BuildInfo.h, via NCO_BUILD_VERSION). This
    // sat frozen at 0.1.0 for the project's whole life, which meant the one version
    // surface RED4ext itself displays never matched anything anyone shipped.
    aInfo->version = RED4EXT_V1_SEMVER(BUILD_VERSION_MAJOR, BUILD_VERSION_MINOR, BUILD_VERSION_PATCH);

    aInfo->runtime = RED4EXT_V1_RUNTIME_VERSION_INDEPENDENT;
    aInfo->sdk = RED4EXT_V1_SDK_VERSION_CURRENT;
}

RED4EXT_C_EXPORT uint32_t Supports()
{
    return RED4EXT_API_VERSION_1;
}
