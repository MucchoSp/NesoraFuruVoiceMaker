// SPDX-License-Identifier: MIT
#include "VoicePreview.h"

#include <filesystem>
#ifdef NESORA_LINKED_PREVIEW
#include <NesoraCAPI.h>
#include <NesoraWave.h>
#include <memory>
#endif
#include <stdexcept>
#include <wx/dynlib.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>
#ifdef __WXMSW__
#include <wx/msw/registry.h>
#endif

namespace fs = std::filesystem;

namespace {
#ifdef NESORA_LINKED_PREVIEW
template<class F> F Api(wxDynamicLibrary& dll, const char* name)
{
    auto address = dll.GetSymbol(wxString::FromAscii(name));
    if (!address) throw std::runtime_error("韻律対応版の音諳ふる本体が必要です。 " + std::string(name));
    return reinterpret_cast<F>(address);
}

void RenderLinked(const fs::path& root, const fs::path& dictionary, const fs::path& snapshot,
                  const std::string& text, const wxString& rules, const wxString& wave, bool aques, bool adjust)
{
    // The standalone VoiceMaker DLL only supports the original HTS preview API.
    const auto filename = fs::u8path(wxDynamicLibrary::CanonicalizeName("NesoraFuruLib").utf8_string());
    const auto exeDir = fs::u8path(wxStandardPaths::Get().GetExecutablePath().utf8_string()).parent_path();
    const auto apps = root / "applications";
    wxDynamicLibrary dll;
    for (const auto& path : {apps / "ProsodyMaker" / filename, root / "nesora" / "0-4.0.1.0" / filename,
                            exeDir / filename}) {
        if (!path.is_absolute()) continue;
        if (fs::is_regular_file(path) && dll.Load(wxString::FromUTF8(path.u8string()), wxDL_VERBATIM | wxDL_NOW))
            break;
    }
    if (!dll.IsLoaded()) throw std::runtime_error("韻律対応版の音諳ふる本体が見つかりません。");
#define NESORA(name) Api<decltype(&nesora_##name)>(dll, "nesora_" #name)
    const auto error = NESORA(get_last_error);
    auto check = [error](int code) {
        if (code) {
            auto message = error();
            throw std::runtime_error(message && *message ? message : "連携試聴に失敗しました。");
        }
    };
    const auto destroy = NESORA(destroy);
    const auto freeProsody = NESORA(destroy_prosody);
    const auto freeWave = NESORA(destroy_wave);
    std::unique_ptr<NesoraHandle, decltype(destroy)> h(NESORA(create)(), destroy);
    std::unique_ptr<NesoraProsodyHandle, decltype(freeProsody)> p(NESORA(create_prosody)(), freeProsody);
    std::unique_ptr<NesoraWaveHandle, decltype(freeWave)> w(NESORA(create_wave)(), freeWave);
    if (!h || !p || !w) throw std::runtime_error("試聴を初期化できません。");
    std::ifstream input(snapshot, std::ios::binary);
    if (!input) throw std::runtime_error("編集中の声を読み込めません。");
    const std::string voice{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    check(NESORA(set_rule_analyzer_from_file)(h.get(), dictionary.string().c_str(), rules.utf8_string().c_str()));
    const auto analyze = aques ? NESORA(analyze_aques) : NESORA(analyze);
    check(analyze(h.get(), text.c_str(), p.get()));
    if (NESORA(prosody_get_frame_count)(p.get()) > 6000)
        throw std::runtime_error("連携試聴は30秒までです。文章を短くしてください。");
    check(NESORA(load_voice_json)(h.get(), voice.c_str()));
    if (adjust) check(NESORA(prosody_apply_voice)(h.get(), p.get()));
    check(NESORA(synthesize_not_adjust_pitch)(h.get(), p.get(), w.get()));
    const auto count = NESORA(wave_get_sample_count)(w.get());
    const auto samples = NESORA(wave_get_samples)(w.get());
    if (!count || !samples || !std::all_of(samples, samples + count, [](double s) { return std::isfinite(s); }) ||
        !writeWavFile(fs::u8path(wave.utf8_string()), std::vector<double>(samples, samples + count),
                      NESORA(wave_get_sample_rate)(w.get())))
        throw std::runtime_error("連携試聴の波形を作成できません。");
#undef NESORA
}
#endif

fs::path RegisteredRoot()
{
    wxString root;
    for (auto name : {wxS("NESORA_FURU_PATH"), wxS("NESORA_FURU_ROOT")}) {
        wxGetEnv(name, &root);
        if (root.empty()) {
#ifdef __WXMSW__
            wxRegKey env(wxRegKey::HKCU, wxS("Environment"));
            if (env.HasValue(name))
                env.QueryValue(name, root);
#endif
        }
        auto path = fs::u8path(root.utf8_string());
        if (path.is_absolute())
            return path;
        root.clear();
    }
    return {};
}
}

int SynthesizePreview(const wxString& voiceDir, const wxString& input, const wxString& wave,
                      const wxString& snapshot, bool aques, const wxString& rules, bool adjust)
{
    // Suppress GUI log dialogs in the worker. The parent displays the error.
    wxLogNull quiet;
    try {
        wxString text;
        {
            wxFile script(input, wxFile::read);
            if (!script.IsOpened() || !script.ReadAll(&text, wxConvUTF8) || text.empty())
                throw std::runtime_error("試聴する文章を読み込めません。");
        }
        const auto utf8 = text.utf8_string();
        if (utf8.size() > 1023)
            throw std::runtime_error("音諳が一度に読める長さを超えています。文章を短くして試してください。");

        const auto voice = fs::u8path(voiceDir.utf8_string());
        const auto registered = RegisteredRoot();
        auto root = registered;
        // Check both voices/<character>/voices/<style> and voices/<legacy>.
        auto container = voice.parent_path();
        if (container.filename() == "voices") {
            auto candidate = container.parent_path();
            if (candidate.parent_path().filename() == "voices")
                candidate = candidate.parent_path().parent_path();
            if (fs::is_directory(candidate / "dictionaries")) root = candidate;
        }
        if (root.empty()) {
            auto exe = fs::u8path(wxStandardPaths::Get().GetExecutablePath().utf8_string());
            auto installed = exe.parent_path().parent_path().parent_path();
            if (fs::is_directory(installed / "dictionaries")) root = installed;
        }
        const auto dictionaries = root / "dictionaries";
        const auto dictionary = dictionaries / "open_jtalk_dic_utf_8-1.11";
        const auto model = dictionaries / "MMDAgent_Example-1.8/Voice/mei/mei_normal.htsvoice";
        if (!rules.empty()) {
#ifdef NESORA_LINKED_PREVIEW
            if (root.empty() || !fs::is_regular_file(dictionary / "sys.dic"))
                throw std::runtime_error("音諳の辞書が見つかりません。");
            // Only resolve executable code relative to the application or registered install.
            const auto exeDir = fs::u8path(wxStandardPaths::Get().GetExecutablePath().utf8_string()).parent_path();
            const auto install = exeDir.parent_path().filename() == "applications"
                ? exeDir.parent_path().parent_path() : registered;
            RenderLinked(install, dictionary, fs::u8path(snapshot.utf8_string()), utf8, rules, wave, aques, adjust);
            return 0;
#else
            throw std::runtime_error("このビルドは連携試聴に対応していません。");
#endif
        }
        if (root.empty() || !fs::is_regular_file(dictionary / "sys.dic") || !fs::is_regular_file(model))
            throw std::runtime_error("音諳の辞書または mei_normal.htsvoice が見つかりません。音諳のインストール先でマネージャーを起動してください。");

        const auto libraryName = wxDynamicLibrary::CanonicalizeName("NesoraFuruLib");
        const auto filename = fs::u8path(libraryName.utf8_string());
        auto library = fs::u8path(wxStandardPaths::Get().GetExecutablePath().utf8_string()).parent_path() / filename;
        if (!fs::is_regular_file(library) && !root.empty())
            library = root / "nesora" / filename;
        wxDynamicLibrary engine;
        if (!fs::is_regular_file(library) ||
            !engine.Load(wxString::FromUTF8(library.u8string()), wxDL_VERBATIM | wxDL_NOW))
            throw std::runtime_error("音諳の合成ライブラリを開けません。声制作器と同じフォルダー、または音諳の nesora フォルダーを確認してください。");
        using Synthesize = const char* (*)(const char*, const char*, const char*, const char*, const char*);
        auto synthesize = reinterpret_cast<Synthesize>(engine.GetSymbol(aques ? "nesora_synthesize_aques_wav" : "nesora_synthesize_wav"));
        if (!synthesize)
            throw std::runtime_error(aques ? "この音諳ライブラリは AquesTalk 記法に対応していません。声制作器に同梱の合成ライブラリを使用してください。" : "この音諳ライブラリは WAV 合成に対応していません。");

        // LoadVoice opens a narrow path. A relative name also works in Unicode voice folders.
        const auto parameters = snapshot.empty() ? voice / "voice.json" : fs::u8path(snapshot.utf8_string());
        fs::current_path(parameters.parent_path());
        if (auto error = synthesize(dictionary.string().c_str(), model.string().c_str(),
                                    parameters.filename().string().c_str(), utf8.c_str(), wave.utf8_string().c_str()))
            throw std::runtime_error(error);
        if (fs::file_size(fs::u8path(wave.utf8_string())) <= 44)
            throw std::runtime_error("読み上げる音がありません。文章を確認してください。");
        return 0;
    } catch (const std::exception& e) {
        // The caller owns this private temporary file and has finished writing the text.
        wxFile diagnostic(input, wxFile::write);
        if (diagnostic.IsOpened() && diagnostic.Write(wxString::FromUTF8(e.what()), wxConvUTF8))
            return 2;
        return 1;
    }
}
