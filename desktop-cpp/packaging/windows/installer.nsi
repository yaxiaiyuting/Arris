Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 32
!include "MUI2.nsh"
!include "FileFunc.nsh"

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\@ARRIS_UNINSTALL_KEY@"
Name "@ARRIS_PRODUCT@"
OutFile "Arris-Setup-x64.exe"
InstallDir "$LOCALAPPDATA\Programs\@ARRIS_PRODUCT@"
VIProductVersion "@PROJECT_VERSION@.0"
VIAddVersionKey "ProductName" "@ARRIS_PRODUCT@"
VIAddVersionKey "ProductVersion" "@PROJECT_VERSION@"
VIAddVersionKey "FileVersion" "@PROJECT_VERSION@"
VIAddVersionKey "FileDescription" "@ARRIS_PRODUCT@ Setup"
VIAddVersionKey "LegalCopyright" "Arris Desktop contributors"
!define MUI_ICON "arris.ico"
!define MUI_UNICON "arris.ico"
!define MUI_WELCOMEPAGE_TEXT "将为当前用户安装 @ARRIS_PRODUCT@，并在开始菜单创建快捷方式。$\r$\n$\r$\n安装位置为 $INSTDIR。更新前请先从托盘退出 Arris。"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\arris-desktop.exe"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "@ARRIS_PRODUCT@ 已卸载。歌单、登录信息和缓存仍保存在 $LOCALAPPDATA\Arris\@ARRIS_APP_ID@。"
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "SimpChinese"

!macro CheckClosed
    ${If} ${FileExists} "$INSTDIR\arris-desktop.exe"
        StrCpy $1 0
        ${Do}
            ClearErrors
            FileOpen $0 "$INSTDIR\arris-desktop.exe" a
            ${IfNot} ${Errors}
                FileClose $0
                ${ExitDo}
            ${EndIf}
            IntOp $1 $1 + 1
            ${If} $1 >= 8
                MessageBox MB_ICONSTOP|MB_OK "请先从系统托盘退出 Arris，再重试。" /SD IDOK
                Abort
            ${EndIf}
            Sleep 500
        ${Loop}
    ${EndIf}
!macroend

Function .onInit
    SetShellVarContext current
    SetRegView 64
    ; During an in-app update the player launches us before it quits. A process
    ; handle also covers playback shutdown and tray cleanup on Windows 7.
    ${GetParameters} $R0
    ${GetOptions} $R0 "/ARRISPID=" $1
    ${IfNot} ${Errors}
    ${AndIf} $1 != ""
        System::Call 'kernel32::OpenProcess(i 0x00100000, i 0, i r1) p .r2'
        ${If} $2 != 0
            System::Call 'kernel32::WaitForSingleObject(p r2, i 30000) i .r3'
            System::Call 'kernel32::CloseHandle(p r2)'
            ${If} $3 != 0
                MessageBox MB_ICONSTOP|MB_OK "Arris 仍在退出，请稍后重新打开安装包。" /SD IDOK
                Abort
            ${EndIf}
        ${EndIf}
    ${EndIf}
    ClearErrors
    StrCpy $INSTDIR "$LOCALAPPDATA\Programs\@ARRIS_PRODUCT@"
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
    File /r "@ARRIS_WINDOWS_PACKAGE@\*"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    CreateShortcut "$SMPROGRAMS\@ARRIS_PRODUCT@.lnk" "$INSTDIR\arris-desktop.exe"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "@ARRIS_PRODUCT@"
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
    ${OrIf} $INSTDIR != "$LOCALAPPDATA\Programs\@ARRIS_PRODUCT@"
        MessageBox MB_ICONSTOP|MB_OK "找不到对应的安装记录，已停止卸载。" /SD IDOK
        Abort
    ${EndIf}
    !insertmacro CheckClosed
FunctionEnd

Section Uninstall
    Delete "$SMPROGRAMS\@ARRIS_PRODUCT@.lnk"
    !include "uninstall-files.nsh"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
    DeleteRegKey HKCU "${UNINSTALL_KEY}"
SectionEnd
