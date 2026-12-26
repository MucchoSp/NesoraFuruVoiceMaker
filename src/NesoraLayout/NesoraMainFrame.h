// 音諳零号機四型
// Copyright (c) 2026 MucchoSP
// SPDX-License-Identifier: MIT
#pragma once

#include <wx/wx.h>
#include "../VoiceDocument.h"
#include "../MakerLink.h"

class wxNotebook;
class VoiceEditor;

class NesoraFuruMainFrame : public wxFrame {
public:
    NesoraFuruMainFrame();
    ~NesoraFuruMainFrame() override;
    void OpenVoice(const wxString& path);

private:
    void StepHistory(bool redo);
    void OnShortcut(wxKeyEvent& event);
    void OnOpen(wxCommandEvent& event);
    void Preview(const nlohmann::ordered_json& voice);
    void StopPreview();
    void UpdatePreviewButton();
    void DisplayVoice(const VoiceDocument& voice);
    void MarkEdited();
    bool SaveVoice(bool saveAs = false);
    bool ConfirmChanges();

    wxString directory_;
    nlohmann::ordered_json data_;
    std::string savedJson_;
    bool dirty_ = false;
    VoiceEditor* editor_;
    wxStaticText* heading_;
    wxNotebook* tabs_;
    wxTextCtrl* overview_;
    wxTextCtrl* json_;
    wxTextCtrl* previewText_;
    wxCheckBox *aquesInput_, *share_;
    MakerLink link_{MakerLink::Side::Voice};
    wxTimer linkTimer_;
    void UpdateLink();
    wxString alternatePreviewText_ = wxS("アメ'ガ/フル。");
    wxButton* previewButton_;
    wxString previewWave_;
};
