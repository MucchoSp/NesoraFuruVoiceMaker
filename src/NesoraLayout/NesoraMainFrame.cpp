// 音諳零号機四型
// Copyright (c) 2026 MucchoSP
// SPDX-License-Identifier: MIT

#include "NesoraMainFrame.h"
#include "VoiceEditor.h"
#include "../VoiceDocument.h"

#include <filesystem>
#include <wx/anybutton.h>
#include <wx/choicdlg.h>
#include <wx/dirdlg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/notebook.h>
#include <wx/sound.h>
#include <wx/stdpaths.h>

namespace {
const wxString appTitle = wxS("音諳ふる 声制作器");
namespace fs = std::filesystem;

wxString VoiceTitle(const wxString& directory, const wxString& name, bool dirty)
{
    const auto dir = fs::u8path(directory.utf8_string());
    const auto parent = dir.parent_path();
    auto label = name;
    if (parent.filename() == "voices" && parent.parent_path().parent_path().filename() == "voices")
        label += wxS("　/　") + wxString::FromUTF8(dir.filename().u8string());
    return label + (dirty ? wxS(" * — ") : wxS(" — ")) + appTitle;
}
}

NesoraFuruMainFrame::NesoraFuruMainFrame()
    : wxFrame(nullptr, wxID_ANY, appTitle), linkTimer_(this)
{
    auto* file = new wxMenu;
    file->Append(wxID_OPEN, wxS("声のフォルダーを開く…\tCtrl+O"));
    file->Append(wxID_SAVE, wxS("声を保存\tCtrl+S"));
    file->Append(wxID_SAVEAS, wxS("名前を付けて保存…\tCtrl+Shift+S"));
    file->AppendSeparator();
    file->Append(wxID_EXIT, wxS("終了"));
    auto* menus = new wxMenuBar;
    menus->Append(file, wxS("ファイル(&F)"));
    auto* edit = new wxMenu;
    edit->Append(wxID_UNDO, wxS("元に戻す\tCtrl+Z"));
    edit->Append(wxID_REDO, wxS("やり直す\tCtrl+Y"));
    menus->Append(edit, wxS("編集(&E)"));
    SetMenuBar(menus);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { StepHistory(false); }, wxID_UNDO);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { StepHistory(true); }, wxID_REDO);
    Bind(wxEVT_CHAR_HOOK, &NesoraFuruMainFrame::OnShortcut, this);
    file->Enable(wxID_SAVE, false);
    file->Enable(wxID_SAVEAS, false);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);

    auto* panel = new wxPanel(this);
    auto* layout = new wxBoxSizer(wxVERTICAL);
    auto* header = new wxBoxSizer(wxHORIZONTAL);
    heading_ = new wxStaticText(panel, wxID_ANY, wxS("声の情報"), wxDefaultPosition,
                                wxDefaultSize, wxST_ELLIPSIZE_END);
    heading_->SetFont(heading_->GetFont().Larger().Bold());
    header->Add(heading_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    layout->Add(header, 0, wxEXPAND | wxALL, FromDIP(12));

    tabs_ = new wxNotebook(panel, wxID_ANY);
    overview_ = new wxTextCtrl(tabs_, wxID_ANY,
        wxS("voice.json が入っているフォルダーを選んでください。"),
        wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
    json_ = new wxTextCtrl(tabs_, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                           wxTE_MULTILINE | wxTE_READONLY | wxHSCROLL | wxTE_RICH2);
    json_->SetFont(wxFontInfo(GetFont().GetPointSize()).Family(wxFONTFAMILY_TELETYPE));
    tabs_->AddPage(overview_, wxS("概要"));
    editor_ = new VoiceEditor(tabs_, data_, [this] { MarkEdited(); },
                              [this](const auto& voice) { Preview(voice); });
    editor_->Disable();
    tabs_->AddPage(editor_, wxS("声を作る"));
    tabs_->AddPage(json_, wxS("voice.json"));
    layout->Add(tabs_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
    auto* preview = new wxStaticBoxSizer(wxVERTICAL, panel, wxS("声の試聴"));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    aquesInput_ = new wxCheckBox(preview->GetStaticBox(), wxID_ANY, wxS("AquesTalk 記法"));
    auto* options = new wxBoxSizer(wxHORIZONTAL);
    options->Add(aquesInput_, 0, wxALIGN_CENTER_VERTICAL);
    share_ = new wxCheckBox(preview->GetStaticBox(), wxID_ANY, wxS("制作器と連携"), wxDefaultPosition, FromDIP(wxSize(190, -1)));
    share_->SetToolTip(wxS("韻律制作器で同じ話し方を開くと、保存前の声と韻律を両方で試聴できます。"));
#if defined(__WXMSW__) && defined(NESORA_LINKED_PREVIEW)
    share_->SetValue(true);
#else
    share_->Disable();
#endif
    options->Add(share_, 0, wxLEFT | wxALIGN_CENTER_VERTICAL, FromDIP(18));
    preview->Add(options, 0, wxLEFT | wxTOP, FromDIP(6));
    share_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { UpdateLink(); });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { UpdateLink(); }, linkTimer_.GetId());
    linkTimer_.Start(180);
    previewText_ = new wxTextCtrl(preview->GetStaticBox(), wxID_ANY, wxS("こんにちは。音諳です。"),
                                  wxDefaultPosition, FromDIP(wxSize(-1, 58)), wxTE_MULTILINE | wxTE_RICH2);
    previewText_->SetName(wxS("試聴する文章"));
    row->Add(previewText_, 1, wxEXPAND | wxRIGHT, FromDIP(8));
    previewButton_ = new wxButton(preview->GetStaticBox(), wxID_ANY, wxS("読み上げ"));
    previewButton_->SetToolTip(wxS("入力欄の外ではスペースキーでも試聴できます。"));
    row->Add(previewButton_, 0, wxALIGN_CENTER_VERTICAL);
    preview->Add(row, 1, wxEXPAND | wxALL, FromDIP(6));
    layout->Add(preview, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
    previewButton_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Preview(editor_->PreviewVoice()); });
    previewText_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { UpdatePreviewButton(); });
    aquesInput_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
        auto previous = previewText_->GetValue();
        previewText_->SetValue(alternatePreviewText_);
        alternatePreviewText_ = previous;
    });
    UpdatePreviewButton();
    panel->SetSizer(layout);
    CreateStatusBar();
    SetStatusText(wxS("声のフォルダーを選択してください"));
    SetClientSize(FromDIP(wxSize(880, 680)));
    Centre();

    Bind(wxEVT_MENU, &NesoraFuruMainFrame::OnOpen, this, wxID_OPEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { SaveVoice(true); }, wxID_SAVEAS);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { SaveVoice(); }, wxID_SAVE);
    tabs_->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent& e) {
        if (e.GetEventObject() == tabs_ && !directory_.empty() && tabs_->GetCurrentPage() != editor_) {
            editor_->CommitCells();
            DisplayVoice(DescribeVoice(data_, std::filesystem::u8path(directory_.utf8_string())));
        }
        e.Skip();
    });
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
        if (e.CanVeto() && !ConfirmChanges()) e.Veto();
        else e.Skip();
    });
}

void NesoraFuruMainFrame::OnOpen(wxCommandEvent&)
{
    wxDirDialog dialog(this, wxS("キャラクターまたは話し方のフォルダーを選択"), directory_,
                       wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK)
        return;
    OpenVoice(dialog.GetPath());
}

void NesoraFuruMainFrame::OpenVoice(const wxString& path)
{
    VoiceDocument voice;
    fs::path directory;
    try {
        directory = fs::absolute(fs::u8path(path.utf8_string())).lexically_normal();
        if (directory.filename().empty()) directory = directory.parent_path();
        if (directory.filename() == "voice.json" && fs::is_regular_file(directory))
            directory = directory.parent_path();
        if (!fs::is_regular_file(directory / "voice.json") && fs::is_directory(directory / "voices")) {
            wxArrayString choices;
            for (const auto& style : fs::directory_iterator(directory / "voices")) {
                std::error_code ec;
                if (fs::is_regular_file(style.path() / "voice.json", ec))
                    choices.Add(wxString::FromUTF8(style.path().filename().u8string()));
            }
            if (choices.empty()) throw std::runtime_error("voices の中に話し方が見つかりません。");
            choices.Sort();
            wxSingleChoiceDialog pick(this, wxS("編集する話し方を選んでください。"),
                                      wxString::FromUTF8(directory.filename().u8string()), choices);
            const auto standard = choices.Index("default");
            pick.SetSelection(standard == wxNOT_FOUND ? 0 : standard);
            if (choices.size() > 1 && pick.ShowModal() != wxID_OK) return;
            directory /= "voices";
            directory /= fs::u8path((choices.size() == 1 ? choices[0] : pick.GetStringSelection()).utf8_string());
        }
        if (!ConfirmChanges()) return;
        voice = ReadVoiceDirectory(directory);
    } catch (const std::exception& error) {
        wxMessageBox(wxString::FromUTF8(error.what()) + "\n\n" + path,
                     wxS("声を読み込めません"), wxOK | wxICON_ERROR, this);
        return;
    }

    StopPreview();
    directory_ = wxString::FromUTF8(directory.u8string());
    data_ = nlohmann::ordered_json::parse(voice.json);
    savedJson_ = voice.json;
    dirty_ = false;
    GetMenuBar()->Enable(wxID_SAVE, true);
    GetMenuBar()->Enable(wxID_SAVEAS, true);
    editor_->Reload();
    editor_->Enable();
    UpdateLink();
    UpdatePreviewButton();
    DisplayVoice(voice);
    tabs_->SetSelection(tabs_->FindPage(overview_));
    SetStatusText(directory_);
}

void NesoraFuruMainFrame::DisplayVoice(const VoiceDocument& voice)
{
    const auto name = wxString::FromUTF8(voice.name);
    heading_->SetLabelText(name);
    SetTitle(VoiceTitle(directory_, name, dirty_));

    overview_->Freeze();
    overview_->Clear();
    wxTextAttr label;
    label.SetFontWeight(wxFONTWEIGHT_BOLD);
    wxTextAttr value;
    value.SetFontWeight(wxFONTWEIGHT_NORMAL);
    for (const auto& field : voice.fields) {
        overview_->SetDefaultStyle(label);
        overview_->AppendText(wxString::FromUTF8(field.label) + "\n");
        overview_->SetDefaultStyle(value);
        overview_->AppendText((field.value.empty() ? wxString(wxS("未指定"))
                                                  : wxString::FromUTF8(field.value)) + "\n\n");
    }
    overview_->SetInsertionPoint(0);
    overview_->ShowPosition(0);
    overview_->Thaw();
    json_->ChangeValue(wxString::FromUTF8(voice.json));
    json_->SetInsertionPoint(0);
    json_->ShowPosition(0);
    heading_->GetParent()->Layout();
}

void NesoraFuruMainFrame::OnShortcut(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    const int modifiers = event.GetModifiers();
    if (key == 'Z' && modifiers == wxMOD_CONTROL) {
        StepHistory(false);
        return;
    }
    if ((key == 'Y' && modifiers == wxMOD_CONTROL) ||
        (key == 'Z' && modifiers == (wxMOD_CONTROL | wxMOD_SHIFT))) {
        StepHistory(true);
        return;
    }
    if (key == WXK_SPACE && modifiers == wxMOD_NONE && previewButton_->IsEnabled()) {
        auto* focus = wxWindow::FindFocus();
        const auto* text = dynamic_cast<wxTextEntryBase*>(focus);
        // Keep Space available for typing and for keyboard activation of other controls.
        if (!(text && text->IsEditable()) &&
            (focus == previewButton_ || !(dynamic_cast<wxAnyButton*>(focus) || dynamic_cast<wxCheckBox*>(focus) ||
                                          dynamic_cast<wxRadioButton*>(focus) || dynamic_cast<wxChoice*>(focus)))) {
            if (!event.IsAutoRepeat()) Preview(editor_->PreviewVoice());
            return;
        }
    }
    event.Skip();
}

void NesoraFuruMainFrame::StepHistory(bool redo)
{
    if (previewText_->HasFocus()) {
        if (redo && previewText_->CanRedo()) previewText_->Redo();
        if (!redo && previewText_->CanUndo()) previewText_->Undo();
        return;
    }
    if (!directory_.empty() && editor_->StepHistory(redo) && tabs_->GetCurrentPage() != editor_)
        DisplayVoice(DescribeVoice(data_, std::filesystem::u8path(directory_.utf8_string())));
}

void NesoraFuruMainFrame::MarkEdited()
{
    auto name = heading_->GetLabelText();
    if (data_.contains("name") && data_["name"].is_string())
        name = wxString::FromUTF8(data_["name"].get_ref<const std::string&>());
    if (name.empty()) name = wxFileName(directory_).GetFullName();
    const bool dirty = data_.dump(2) != savedJson_;
    if (dirty_ == dirty && name == heading_->GetLabelText()) return;
    dirty_ = dirty;
    heading_->SetLabelText(name);
    heading_->GetParent()->Layout();
    SetTitle(VoiceTitle(directory_, name, dirty_));
}

bool NesoraFuruMainFrame::SaveVoice(bool saveAs)
{
    if (directory_.empty() || !editor_->FinishEditing()) return false;
    wxString destination = directory_;
    if (saveAs) {
        wxDirDialog dialog(this, wxS("保存する話し方のフォルダーを選択または作成（キャラクター内の voices の下）"), directory_);
        if (dialog.ShowModal() != wxID_OK) return false;
        destination = dialog.GetPath();
        const auto dest = fs::u8path(destination.utf8_string());
        std::error_code ec;
        if (!fs::is_regular_file(dest / "voice.json", ec) &&
            (fs::is_directory(dest / "voices", ec) || dest.filename() == "voices")) {
            wxMessageBox(wxS("voices の中に話し方ごとのフォルダーを作り、そのフォルダーを選んでください。"),
                         wxS("保存先の確認"), wxOK | wxICON_INFORMATION, this);
            return false;
        }
    }
    const wxFileName target(destination, "voice.json");
    const bool sameFile = target.SameAs(wxFileName(directory_, "voice.json"));
    if (!sameFile && target.FileExists() &&
        wxMessageBox(target.GetFullPath() + wxS(" を上書きしますか？"), wxS("名前を付けて保存"),
                     wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
        return false;
    if (!editor_->ConfirmDraft()) return false;
    if (sameFile && !dirty_) return true;
    const auto dir = std::filesystem::u8path(destination.utf8_string());
    try {
        if (sameFile && ReadVoiceDirectory(dir).json != savedJson_)
            throw std::runtime_error("編集中に voice.json が外部で変更されました。フォルダーを開き直して内容を確認してください。");
        const auto voice = DescribeVoice(data_, dir);
        wxTempFile file(target.GetFullPath());
        if (!file.IsOpened() || !file.Write(wxString::FromUTF8(voice.json) + "\n", wxConvUTF8) || !file.Commit())
            throw std::runtime_error("voice.json に書き込めません。フォルダーの書き込み権限を確認してください。");
        directory_ = destination;
        UpdateLink();
        savedJson_ = voice.json;
        dirty_ = false;
        DisplayVoice(voice);
        SetStatusText(wxS("保存しました　") + directory_);
        return true;
    } catch (const std::exception& e) {
        wxMessageBox(wxString::FromUTF8(e.what()), wxS("保存できません"), wxOK | wxICON_ERROR, this);
        return false;
    }
}

bool NesoraFuruMainFrame::ConfirmChanges()
{
    editor_->CommitCells();
    if (!dirty_ && !editor_->HasDraft()) return true;
    wxMessageDialog dialog(this, wxS("編集した声を保存しますか？"), wxS("未保存の変更"),
                           wxYES_NO | wxCANCEL | wxICON_QUESTION);
    dialog.SetYesNoLabels(wxS("保存"), wxS("変更を破棄"));
    const int answer = dialog.ShowModal();
    return answer == wxID_NO || (answer == wxID_YES && SaveVoice());
}

void NesoraFuruMainFrame::UpdateLink()
{
    const auto folder = share_->IsChecked() ? fs::u8path(directory_.utf8_string()) : fs::path{};
    // Includes the uncommitted abstract controls, plus undo/redo and resets.
    ShowLinkState(share_, link_.Exchange(folder, folder.empty() ? std::string{} : editor_->PreviewVoice().dump()));
}

NesoraFuruMainFrame::~NesoraFuruMainFrame()
{
    linkTimer_.Stop();
    StopPreview();
}

void NesoraFuruMainFrame::StopPreview()
{
    if (!previewWave_.empty()) {
        wxSound::Stop();
        wxRemoveFile(previewWave_);
        previewWave_.clear();
    }
}

void NesoraFuruMainFrame::UpdatePreviewButton()
{
    previewButton_->Enable(!directory_.empty() && !previewText_->GetValue().Trim().Trim(false).empty());
}

void NesoraFuruMainFrame::Preview(const nlohmann::ordered_json& voice)
{
    auto text = previewText_->GetValue().Trim().Trim(false);
    if (directory_.empty()) return;
    if (text.empty()) {
        previewText_->SetFocus();
        return;
    }
    if (!editor_->FinishEditing()) return;
    StopPreview();
    UpdateLink();
    wxString error;
    wxString rulesPath;
    wxString adjust;
    if (!link_.Peer().empty()) {
        try {
            const auto shared = nlohmann::ordered_json::parse(link_.Peer());
            adjust = shared.at("adjust").get<bool>() ? "1" : "0";
            const auto bytes = shared.at("rules").dump();
            wxFile rules;
            rulesPath = wxFileName::CreateTempFileName("nesora-rules-", &rules);
            if (rulesPath.empty() || rules.Write(bytes.data(), bytes.size()) != bytes.size() || !rules.Close())
                throw std::runtime_error("韻律の一時ファイルを作成できません。");
        } catch (const std::exception& e) {
            if (!rulesPath.empty()) wxRemoveFile(rulesPath);
            wxMessageBox(wxString::FromUTF8(e.what()), wxS("韻律を受け取れません"), wxOK | wxICON_ERROR, this);
            return;
        }
    }
    wxFile script;
    const wxString input = wxFileName::CreateTempFileName("nesora-text-", &script);
    wxFile draft;
    const wxString snapshot = wxFileName::CreateTempFileName("nesora-voice-", &draft);
    previewWave_ = wxFileName::CreateTempFileName("nesora-wave-");
    if (input.empty() || previewWave_.empty() || snapshot.empty() ||
        !draft.Write(wxString::FromUTF8(voice.dump()), wxConvUTF8) || !draft.Close() ||
        !script.Write(text, wxConvUTF8) || !script.Close()) {
        error = wxS("試聴用の一時ファイルを用意できません。");
    } else {
        const wxString exe = wxStandardPaths::Get().GetExecutablePath();
        const wchar_t* args[] = {exe.wc_str(), aquesInput_->IsChecked() ? L"--synthesize-aques-preview" : L"--synthesize-preview", directory_.wc_str(),
                                 input.wc_str(), previewWave_.wc_str(), snapshot.wc_str(),
                                 rulesPath.empty() ? nullptr : rulesPath.wc_str(), adjust.wc_str(), nullptr};
        SetStatusText(wxS("音声を合成しています…"));
        GetStatusBar()->Update();
        const long status = wxExecute(args, wxEXEC_SYNC | wxEXEC_HIDE_CONSOLE);
        if (status != 0) {
            error = wxS("音諳で音声を合成できませんでした。");
            if (status == 2) {
                wxFile diagnostic(input);
                wxString detail;
                if (diagnostic.IsOpened() && diagnostic.ReadAll(&detail, wxConvUTF8) && !detail.empty())
                    error += "\n" + detail;
            }
        } else if (!wxSound::Play(previewWave_, wxSOUND_ASYNC)) {
            error = wxS("音声を再生できません。音声出力デバイスを確認してください。");
        }
    }
    if (script.IsOpened())
        script.Close();
    if (!input.empty())
        wxRemoveFile(input);
    if (draft.IsOpened()) draft.Close();
    if (!snapshot.empty()) wxRemoveFile(snapshot);
    if (!rulesPath.empty()) wxRemoveFile(rulesPath);
    SetStatusText(directory_);
    if (!error.empty()) {
        StopPreview();
        wxMessageBox(error, wxS("試聴できません"), wxOK | wxICON_ERROR, this);
    }
}
