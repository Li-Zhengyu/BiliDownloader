#define AppName "B站下载器"
#define AppVersion "2.0.2"
#define AppExe "BiliDownloader.exe"
#define AppURL "https://github.com/Li-Zhengyu/BiliDownloader"

[Setup]
AppId={{B7E4C1A2-3D5F-4C9B-8E21-A6F0D7C4B913}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Li-Zhengyu
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}/issues
AppUpdatesURL={#AppURL}/releases
VersionInfoVersion=2.0.2.0
VersionInfoDescription={#AppName} 安装程序
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}
DefaultDirName={autopf}\BiliDownloader
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=BiliDownloader-{#AppVersion}-setup
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
WizardImageFile=wizard.bmp
WizardSmallImageFile=wizard-small.bmp
WizardImageStretch=no
WizardSizePercent=110
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=admin
CloseApplications=yes
RestartApplications=no
AllowNoIcons=yes
ShowLanguageDialog=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[Messages]
WelcomeLabel1=欢迎安装 [name]
WelcomeLabel2=即将在你的电脑上安装 [name/ver]。%n%n这是一个免费、开源、无广告的 B 站视频下载器，支持视频 / 音频 / AI 字幕下载，多分P与合集批量处理，并支持应用内自动更新。%n%n点击「下一步」继续。
WizardSelectDir=选择安装位置
SelectDirDesc=选择 {#AppName} 的安装文件夹
SelectDirLabel3=安装程序将把 [name] 安装到以下文件夹，点击「下一步」继续。
SelectDirBrowseLabel=如需更换位置，请点击「浏览」。
WizardSelectProgramGroup=选择开始菜单文件夹
SelectStartMenuFolderDesc=选择 {#AppName} 在开始菜单中的显示位置
SelectStartMenuFolderLabel3=安装程序将在以下开始菜单文件夹中创建程序快捷方式，点击「下一步」继续。
NoProgramGroupCheck2=不创建开始菜单文件夹
SelectTasksDesc=选择附加任务
SelectTasksLabel2=请选择安装程序需要执行的附加任务，然后点击「下一步」。
ReadyLabel1=准备就绪，可以开始安装
ReadyLabel2a=点击「安装」开始安装；如需修改设置，请点击「上一步」。
ReadyLabel2b=点击「安装」开始安装。
InstallingLabel=正在安装 [name]，请稍候…
FinishedHeadingLabel=[name] 安装完成
FinishedLabelNoIcons=点击「完成」退出安装程序。
FinishedLabel=点击「完成」退出安装程序，{#AppName} 已安装到你的电脑上。
ButtonNext=下一步(&N) >
ButtonBack=< 上一步(&B)
ButtonInstall=安装(&I)
ButtonFinish=完成(&F)
ButtonCancel=取消(&C)
ButtonBrowse=浏览(&R)...
ButtonYes=是(&Y)
ButtonNo=否(&N)
ConfirmUninstall=确定要卸载 {#AppName} 吗？%n%n已下载的视频和字幕文件不会被删除。
UninstalledAll={#AppName} 已成功卸载。

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务："; Flags: checkedonce

[Files]
Source: "..\..\dist\winapp\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\卸载 {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "立即启动 {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
function IsAppRunning(): Boolean;
var
  ResultCode: Integer;
begin
  Result := False;
  if Exec('cmd.exe', '/c tasklist /FI "IMAGENAME eq BiliDownloader.exe" /NH | find /I "BiliDownloader.exe"',
          '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := (ResultCode = 0);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectDir) and IsAppRunning() then
  begin
    if MsgBox('检测到 B站下载器 正在运行。' + #13#10 + '继续安装将关闭正在运行的程序，是否继续？',
              mbConfirmation, MB_YESNO) = IDNO then
      Result := False;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
begin
  if CurStep = ssInstall then
    Exec('cmd.exe', '/c taskkill /IM BiliDownloader.exe /F', '', SW_HIDE,
         ewWaitUntilTerminated, ResultCode);
end;
