; The builder supplies an audited file inventory. Never use recursive uninstall.
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!ifndef RELEASE_VERSION
!error "Define RELEASE_VERSION"
!endif
!ifndef PAYLOAD_ROOT
!error "Define PAYLOAD_ROOT"
!endif
!ifndef OUTPUT_FILE
!error "Define OUTPUT_FILE"
!endif
!ifndef FILES_INCLUDE
!error "Define FILES_INCLUDE"
!endif
!include "${FILES_INCLUDE}"

Name "Corpus Workbench ${RELEASE_VERSION}"
OutFile "${OUTPUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\CorpusWorkbench"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "ESP-OS Corpus Workbench"
ShowInstDetails show
ShowUninstDetails show
VIProductVersion "${RELEASE_VERSION}"
VIAddVersionKey "ProductName" "Corpus Workbench"
VIAddVersionKey "FileDescription" "Corpus Workbench Windows x64 installer"
VIAddVersionKey "FileVersion" "${RELEASE_VERSION}"
VIAddVersionKey "ProductVersion" "${RELEASE_VERSION}"
VIAddVersionKey "LegalCopyright" "Corpus Workbench contributors"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${PAYLOAD_ROOT}\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var Isolated
Var OldIsolated

Function .onInit
    SetShellVarContext current
    SetRegView 64
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP "Corpus Workbench requires 64-bit Windows." /SD IDOK
        SetErrorLevel 2
        Abort
    ${EndIf}
    StrCpy $Isolated "0"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/ISOLATED" $1
    ${IfNot} ${Errors}
        StrCpy $Isolated "1"
    ${EndIf}
FunctionEnd

Section "Corpus Workbench" Application
    ; Upgrade only an installation carrying our product/ownership marker. An
    ; isolated run cannot uninstall a production installation or vice versa.
    IfFileExists "$INSTDIR\install-mode.ini" existing_installation check_directory
existing_installation:
    ReadINIStr $0 "$INSTDIR\install-mode.ini" "Installer" "Product"
    StrCmp $0 "CorpusWorkbench" 0 foreign_directory
    ReadINIStr $OldIsolated "$INSTDIR\install-mode.ini" "Installer" "Isolated"
    StrCmp $OldIsolated $Isolated 0 foreign_directory
    IfFileExists "$INSTDIR\Uninstall.exe" 0 foreign_directory
    ExecWait '$\"$INSTDIR\Uninstall.exe$\" /S _?=$INSTDIR' $0
    StrCmp $0 "0" 0 upgrade_failed
    Delete "$INSTDIR\Uninstall.exe"
    Goto install_files
check_directory:
    ; First installations require an empty/new directory. Unknown files in an
    ; existing owned installation survive upgrades through exact file removal.
    FindFirst $0 $1 "$INSTDIR\*"
    IfErrors empty_directory
directory_entry:
    StrCmp $1 "." next_entry
    StrCmp $1 ".." next_entry
    StrCmp $1 "" empty_directory_close
    FindClose $0
    Goto foreign_directory
next_entry:
    FindNext $0 $1
    IfErrors empty_directory_close directory_entry
empty_directory_close:
    FindClose $0
empty_directory:
    Goto install_files
foreign_directory:
    MessageBox MB_ICONSTOP "Choose a new directory or an owned Corpus Workbench installation with the same installation mode. Existing files were not changed." /SD IDOK
    SetErrorLevel 3
    Abort
upgrade_failed:
    MessageBox MB_ICONSTOP "The previous Corpus Workbench installation could not be removed. Close that application and try again." /SD IDOK
    SetErrorLevel 4
    Abort
install_files:
    SetOutPath "$INSTDIR"
    !insertmacro InstallOwnedFiles
    SetOutPath "$INSTDIR"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Product" "CorpusWorkbench"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Version" "${RELEASE_VERSION}"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Isolated" "$Isolated"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    StrCmp $Isolated "1" installed
    WriteRegStr HKCU "Software\ESP-OS\CorpusWorkbench" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "DisplayName" "Corpus Workbench"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "DisplayVersion" "${RELEASE_VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "DisplayIcon" "$INSTDIR\CorpusWorkbench.exe"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "Publisher" "ESP-OS"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "UninstallString" '$\"$INSTDIR\Uninstall.exe$\"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "QuietUninstallString" '$\"$INSTDIR\Uninstall.exe$\" /S'
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench" "NoRepair" 1
    CreateDirectory "$SMPROGRAMS\Corpus Workbench"
    CreateShortcut "$SMPROGRAMS\Corpus Workbench\Corpus Workbench.lnk" "$INSTDIR\CorpusWorkbench.exe" "" "$INSTDIR\CorpusWorkbench.exe"
    CreateShortcut "$SMPROGRAMS\Corpus Workbench\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
installed:
SectionEnd

Function un.onInit
    SetShellVarContext current
    SetRegView 64
    ReadINIStr $0 "$INSTDIR\install-mode.ini" "Installer" "Product"
    StrCmp $0 "CorpusWorkbench" 0 invalid_ownership
    ReadINIStr $Isolated "$INSTDIR\install-mode.ini" "Installer" "Isolated"
    StrCmp $Isolated "0" valid_ownership
    StrCmp $Isolated "1" valid_ownership
invalid_ownership:
    SetErrorLevel 3
    Abort
valid_ownership:
FunctionEnd

Section "Uninstall"
    !insertmacro UninstallOwnedFiles
    Delete "$INSTDIR\install-manifest.json"
    StrCmp $Isolated "1" unregister_done
    ; An older/custom-prefix uninstall must not unregister another installation.
    ReadRegStr $0 HKCU "Software\ESP-OS\CorpusWorkbench" "InstallDir"
    StrCmp $0 "$INSTDIR" 0 unregister_done
    Delete "$SMPROGRAMS\Corpus Workbench\Corpus Workbench.lnk"
    Delete "$SMPROGRAMS\Corpus Workbench\Uninstall.lnk"
    RMDir "$SMPROGRAMS\Corpus Workbench"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench"
    DeleteRegValue HKCU "Software\ESP-OS\CorpusWorkbench" "InstallDir"
    DeleteRegKey /ifempty HKCU "Software\ESP-OS\CorpusWorkbench"
unregister_done:
    Delete "$INSTDIR\install-mode.ini"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
