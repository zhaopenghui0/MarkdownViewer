; Inno Setup 6 script for 墨阅 (MoYue)
; Build via: .\build.ps1 -Installer

#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

#define AppName "墨阅"
#define AppExeName "MoYueMarkdown.exe"
#define AppPublisher "墨阅"
#define AppRegKey "MoYue"
#define MarkdownProgId "MoYue.Markdown"

[Setup]
AppId={{7B6E3E2C-9F41-4A18-B7E2-3D0F9A5C8124}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
; Default path adapts to install mode: %LOCALAPPDATA%\Programs\MoYue (current user)
; or C:\Program Files\MoYue (all users). Users can change it freely and upgrades reuse it.
DefaultDirName={autopf}\MoYue
DisableDirPage=no
UsePreviousAppDir=yes
DefaultGroupName={#AppName}
AllowNoIcons=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist\installer
OutputBaseFilename=MoYue-Setup-{#AppVersion}-x64
SetupIconFile=..\src\moyue.ico
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
WizardSizePercent=100,100
AppMutex=MoYueMarkdownRunning,Global\MoYueMarkdownRunning
CloseApplications=yes
CloseApplicationsFilter=MoYueMarkdown.exe,WebView2Loader.dll
RestartApplications=no
ChangesAssociations=yes

[Languages]
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "contextmenu"; Description: "为 .md / .markdown 文件添加右键菜单“使用墨阅打开”"; GroupDescription: "文件集成:"; Flags: unchecked

[Files]
Source: "..\dist\MoYueMarkdown.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\WebView2Loader.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Always register Open With / Capabilities under HKA (HKCU for current user, HKLM for all users)
; so 「墨阅」 is always selectable in "打开方式" and Windows "默认应用".
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#AppName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".md"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".markdown"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""

Root: HKA; Subkey: "Software\Classes\{#MarkdownProgId}"; ValueType: string; ValueName: ""; ValueData: "Markdown 文档"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#MarkdownProgId}"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "Markdown 文档"
Root: HKA; Subkey: "Software\Classes\{#MarkdownProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",0"
Root: HKA; Subkey: "Software\Classes\{#MarkdownProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""

Root: HKA; Subkey: "Software\Classes\.md\OpenWithProgids"; ValueType: none; ValueName: "{#MarkdownProgId}"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.markdown\OpenWithProgids"; ValueType: none; ValueName: "{#MarkdownProgId}"; Flags: uninsdeletevalue

Root: HKA; Subkey: "Software\{#AppRegKey}\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\{#AppRegKey}\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "轻巧、流畅的本地 Markdown 查看与编辑器"
Root: HKA; Subkey: "Software\{#AppRegKey}\Capabilities\FileAssociations"; ValueType: string; ValueName: ".md"; ValueData: "{#MarkdownProgId}"
Root: HKA; Subkey: "Software\{#AppRegKey}\Capabilities\FileAssociations"; ValueType: string; ValueName: ".markdown"; ValueData: "{#MarkdownProgId}"
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "{#AppRegKey}"; ValueData: "Software\{#AppRegKey}\Capabilities"; Flags: uninsdeletevalue

; Optional Explorer context menu for Markdown files only
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\MoYueOpen"; ValueType: string; ValueName: ""; ValueData: "使用墨阅打开"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\MoYueOpen"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#AppExeName}"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\MoYueOpen\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.markdown\shell\MoYueOpen"; ValueType: string; ValueName: ""; ValueData: "使用墨阅打开"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.markdown\shell\MoYueOpen"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#AppExeName}"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.markdown\shell\MoYueOpen\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Tasks: contextmenu

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  SHCNE_ASSOCCHANGED = $08000000;
  SHCNF_IDLIST = $0000;
  WebView2ClientKey = 'EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';

var
  DefaultMdCheckBox: TNewCheckBox;
  DefaultMdHintLabel: TNewStaticText;

procedure SHChangeNotify(wEventId: Integer; uFlags: Cardinal; dwItem1, dwItem2: Cardinal);
  external 'SHChangeNotify@shell32.dll stdcall';

function IsValidWebView2Version(const RootKey: Integer; const SubKey: String): Boolean;
var
  Ver: String;
begin
  Result := RegQueryStringValue(RootKey, SubKey, 'pv', Ver) and
            (Ver <> '') and (Ver <> '0.0.0.0');
end;

function HasWebView2Runtime(): Boolean;
begin
  Result := IsValidWebView2Version(HKLM32, 'SOFTWARE\Microsoft\' + WebView2ClientKey) or
            IsValidWebView2Version(HKLM64, 'SOFTWARE\Microsoft\' + WebView2ClientKey) or
            IsValidWebView2Version(HKCU, 'Software\Microsoft\' + WebView2ClientKey);
end;

function InitializeSetup(): Boolean;
var
  ErrorCode: Integer;
begin
  Result := True;
  if not HasWebView2Runtime() and not WizardSilent() then
  begin
    if MsgBox(
      '未检测到 Microsoft Edge WebView2 Runtime。' + #13#10 +
      '“墨阅”需要该组件才能正常运行（Windows 11 已自带）。' + #13#10#13#10 +
      '是否打开微软官方下载页面？' + #13#10 +
      '（点击“否”仍可继续安装软件，稍后再安装运行时即可。）',
      mbConfirmation, MB_YESNO) = IDYES then
    begin
      ShellExec('open', 'https://developer.microsoft.com/zh-cn/microsoft-edge/webview2/',
                '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode);
    end;
  end;
end;

procedure InitializeWizard();
var
  ShrinkX, ShrinkY: Integer;
begin
  { Keep the wizard compact instead of Inno Setup's tall default layout. }
  ShrinkX := ScaleX(36);
  ShrinkY := ScaleY(84);
  WizardForm.ClientWidth := WizardForm.ClientWidth - ShrinkX;
  WizardForm.ClientHeight := WizardForm.ClientHeight - ShrinkY;

  { Re-fit Welcome / Finished banners and body labels for the compact height. }
  WizardForm.WizardBitmapImage.Height := WizardForm.OuterNotebook.Height;
  WizardForm.WizardBitmapImage2.Height := WizardForm.OuterNotebook.Height;
  WizardForm.WelcomeLabel2.Width := WizardForm.WelcomePage.ClientWidth - WizardForm.WelcomeLabel2.Left - ScaleX(18);
  WizardForm.FinishedLabel.Width := WizardForm.FinishedPage.ClientWidth - WizardForm.FinishedLabel.Left - ScaleX(18);

  { Shift bottom-anchored controls inside the directory and start-menu pages. }
  WizardForm.DiskSpaceLabel.Top := WizardForm.SelectDirPage.ClientHeight - WizardForm.DiskSpaceLabel.Height - ScaleY(8);
  WizardForm.NoIconsCheck.Top := WizardForm.SelectProgramGroupPage.ClientHeight - WizardForm.NoIconsCheck.Height - ScaleY(8);

  WizardForm.Left := WizardForm.Left + (ShrinkX div 2);
  WizardForm.Top := WizardForm.Top + (ShrinkY div 2);

  DefaultMdCheckBox := TNewCheckBox.Create(WizardForm);
  DefaultMdCheckBox.Parent := WizardForm.FinishedPage;
  DefaultMdCheckBox.Left := WizardForm.RunList.Left;
  DefaultMdCheckBox.Top := WizardForm.RunList.Top + ScaleY(28);
  DefaultMdCheckBox.Width := WizardForm.FinishedPage.ClientWidth - WizardForm.RunList.Left - ScaleX(14);
  DefaultMdCheckBox.Height := ScaleY(20);
  DefaultMdCheckBox.Caption := '设为 .md / .markdown 默认打开方式';
  DefaultMdCheckBox.Checked := False;

  DefaultMdHintLabel := TNewStaticText.Create(WizardForm);
  DefaultMdHintLabel.Parent := WizardForm.FinishedPage;
  DefaultMdHintLabel.Left := DefaultMdCheckBox.Left + ScaleX(18);
  DefaultMdHintLabel.Top := DefaultMdCheckBox.Top + ScaleY(22);
  DefaultMdHintLabel.Width := DefaultMdCheckBox.Width - ScaleX(18);
  DefaultMdHintLabel.AutoSize := False;
  DefaultMdHintLabel.WordWrap := True;
  DefaultMdHintLabel.Height := ScaleY(36);
  DefaultMdHintLabel.Caption := '若系统已绑定其他默认软件，点“完成”后会打开默认应用设置供确认。';
  DefaultMdHintLabel.Font.Color := clGrayText;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  ItemCount: Integer;
begin
  if (CurPageID = wpFinished) and Assigned(DefaultMdCheckBox) then
  begin
    { Use a concise summary so both checkboxes and the hint fit comfortably. }
    WizardForm.FinishedLabel.AutoSize := False;
    WizardForm.FinishedLabel.WordWrap := True;
    WizardForm.FinishedLabel.Caption := '墨阅已安装完成，可点击“完成”退出安装向导。';
    WizardForm.FinishedLabel.Height := ScaleY(24);
    WizardForm.RunList.Top := WizardForm.FinishedLabel.Top + WizardForm.FinishedLabel.Height + ScaleY(10);
    WizardForm.RunList.Width := WizardForm.FinishedPage.ClientWidth - WizardForm.RunList.Left - ScaleX(14);
    ItemCount := WizardForm.RunList.Items.Count;
    if ItemCount <= 1 then
      WizardForm.RunList.Height := ScaleY(26)
    else
      WizardForm.RunList.Height := ScaleY(ItemCount * 24 + 4);
    WizardForm.RunList.BringToFront;
    WizardForm.RunList.Invalidate;
    DefaultMdCheckBox.Top := WizardForm.RunList.Top + WizardForm.RunList.Height + ScaleY(6);
    DefaultMdHintLabel.Top := DefaultMdCheckBox.Top + ScaleY(22);
    DefaultMdCheckBox.Visible := not WizardSilent();
    DefaultMdHintLabel.Visible := not WizardSilent();
  end;
end;

function IsOtherAppUserChoice(const Ext: String): Boolean;
var
  ProgId: String;
begin
  Result := False;
  if RegQueryStringValue(
       HKCU,
       'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\' + Ext + '\UserChoice',
       'ProgId', ProgId) then
  begin
    if (ProgId <> '') and
       (CompareText(ProgId, '{#MarkdownProgId}') <> 0) and
       (CompareText(ProgId, 'Applications\{#AppExeName}') <> 0) then
      Result := True;
  end;
end;

procedure ApplyDefaultMarkdownAssociation();
var
  NeedsSettings: Boolean;
  ErrorCode: Integer;
  SettingsUri: String;
begin
  NeedsSettings := False;

  if IsOtherAppUserChoice('.md') then
    NeedsSettings := True
  else
    RegWriteStringValue(HKA, 'Software\Classes\.md', '', '{#MarkdownProgId}');

  if IsOtherAppUserChoice('.markdown') then
    NeedsSettings := True
  else
    RegWriteStringValue(HKA, 'Software\Classes\.markdown', '', '{#MarkdownProgId}');

  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);

  if NeedsSettings then
  begin
    if IsAdminInstallMode() then
      SettingsUri := 'ms-settings:defaultapps?registeredAppMachine={#AppRegKey}'
    else
      SettingsUri := 'ms-settings:defaultapps?registeredAppUser={#AppRegKey}';

    if not ShellExec('open', SettingsUri, '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode) then
      ShellExec('open', 'ms-settings:defaultapps', '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode);
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpFinished) and not WizardSilent() and
     Assigned(DefaultMdCheckBox) and DefaultMdCheckBox.Checked then
  begin
    ApplyDefaultMarkdownAssociation();
  end;
end;

procedure CleanDefaultAssocIfOurs(const Ext: String);
var
  ProgId: String;
begin
  if RegQueryStringValue(HKA, 'Software\Classes\' + Ext, '', ProgId) and
     (CompareText(ProgId, '{#MarkdownProgId}') = 0) then
    RegDeleteValue(HKA, 'Software\Classes\' + Ext, '');
end;

function InitializeUninstall(): Boolean;
begin
  Result := True;
  { Extra guard for instances started from builds prior to the named mutex. }
  while FindWindowByClassName('MoYueWebViewMarkdown') <> 0 do
  begin
    if UninstallSilent() then
    begin
      Result := False;
      Exit;
    end;
    if MsgBox(
      '检测到“墨阅”正在运行。' + #13#10 +
      '请先保存文档并关闭所有“墨阅”窗口，再点击“重试”继续卸载（以免残留正在占用的程序文件）。',
      mbError, MB_RETRYCANCEL) <> IDRETRY then
    begin
      Result := False;
      Exit;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
  begin
    CleanDefaultAssocIfOurs('.md');
    CleanDefaultAssocIfOurs('.markdown');
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  end;
end;
