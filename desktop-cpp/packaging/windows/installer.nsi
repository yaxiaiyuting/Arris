Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 32
!include "MUI2.nsh"

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ArrisDesktop"
Name "Arris Desktop"
OutFile "Arris-Setup-x64.exe"
InstallDir "$LOCALAPPDATA\Programs\Arris Desktop"
VIProductVersion "@PROJECT_VERSION@.0"
VIAddVersionKey "ProductName" "Arris Desktop"
VIAddVersionKey "ProductVersion" "@PROJECT_VERSION@"
VIAddVersionKey "FileVersion" "@PROJECT_VERSION@"
VIAddVersionKey "FileDescription" "Arris Desktop Setup"
VIAddVersionKey "LegalCopyright" "Arris Desktop contributors"
!define MUI_ICON "arris.ico"
!define MUI_UNICON "arris.ico"
!define MUI_WELCOMEPAGE_TEXT "将为当前用户安装 Arris Desktop，并在开始菜单创建快捷方式。$\r$\n$\r$\n安装位置为 $INSTDIR。更新前请先从托盘退出 Arris。"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\arris-desktop.exe"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "Arris Desktop 已卸载。歌单、登录信息和缓存仍保存在 $LOCALAPPDATA\Arris\arris-desktop。"
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "SimpChinese"

!macro CheckClosed
    ${If} ${FileExists} "$INSTDIR\arris-desktop.exe"
        ClearErrors
        FileOpen $0 "$INSTDIR\arris-desktop.exe" a
        ${If} ${Errors}
            MessageBox MB_ICONSTOP|MB_OK "请先从系统托盘退出 Arris，再重试。" /SD IDOK
            Abort
        ${EndIf}
        FileClose $0
    ${EndIf}
!macroend

Function .onInit
    SetShellVarContext current
    SetRegView 64
    StrCpy $INSTDIR "$LOCALAPPDATA\Programs\Arris Desktop"
    ReadRegStr $0 HKCU "${UNINSTALL_KEY}" "InstallLocation"
    ${If} ${FileExists} "$INSTDIR\*.*"
    ${AndIf} $0 != "$INSTDIR"
        MessageBox MB_ICONSTOP|MB_OK "安装目录已存在。请先将其中的文件移到其他位置。$\r$\n$INSTDIR" /SD IDOK
        Abort
    ${EndIf}
    !insertmacro CheckClosed
FunctionEnd

Section
    SetOutPath "$INSTDIR"
    File /r "Arris-Windows-x64\*"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    CreateShortcut "$SMPROGRAMS\Arris Desktop.lnk" "$INSTDIR\arris-desktop.exe"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "Arris Desktop"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "@PROJECT_VERSION@"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\arris-desktop.exe"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Function un.onInit
    SetShellVarContext current
    SetRegView 64
    ReadRegStr $0 HKCU "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 != "$INSTDIR"
    ${OrIf} $INSTDIR != "$LOCALAPPDATA\Programs\Arris Desktop"
        MessageBox MB_ICONSTOP|MB_OK "找不到对应的安装记录，已停止卸载。" /SD IDOK
        Abort
    ${EndIf}
    !insertmacro CheckClosed
FunctionEnd

Section Uninstall
    Delete "$SMPROGRAMS\Arris Desktop.lnk"
    !include "uninstall-files.nsh"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
    DeleteRegKey HKCU "${UNINSTALL_KEY}"
SectionEnd
