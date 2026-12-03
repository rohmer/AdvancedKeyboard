; The builder supplies an audited file inventory. Never use recursive uninstall.
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!ifndef TARGET_ARCH
!define TARGET_ARCH "x64"
!endif
!if "${TARGET_ARCH}" != "x64"
!if "${TARGET_ARCH}" != "x86"
!error "TARGET_ARCH must be x64 or x86"
!endif
!endif
!ifndef RELEASE_VERSION
!error "Define RELEASE_VERSION"
!endif
!ifndef FILE_VERSION
; Preserve direct builds of the original four-component releases.
!define FILE_VERSION "${RELEASE_VERSION}"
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

; The same canonical asset brands the EXE, window, setup and uninstaller.
; Resolve relative to this script, never the caller's working directory.
!define MUI_ICON "${__FILEDIR__}\..\Resources\CorpusWorkbench.ico"
!define MUI_UNICON "${__FILEDIR__}\..\Resources\CorpusWorkbench.ico"

Name "Corpus Workbench ${RELEASE_VERSION}"
OutFile "${OUTPUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\CorpusWorkbench"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "ESP-OS Corpus Workbench"
ShowInstDetails show
ShowUninstDetails show
VIProductVersion "${FILE_VERSION}"
VIAddVersionKey "ProductName" "Corpus Workbench"
VIAddVersionKey "FileDescription" "Corpus Workbench Windows ${TARGET_ARCH} installer"
VIAddVersionKey "FileVersion" "${FILE_VERSION}"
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
!if "${TARGET_ARCH}" == "x64"
    SetRegView 64
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP "Corpus Workbench requires 64-bit Windows." /SD IDOK
        SetErrorLevel 2
        Abort
    ${EndIf}
!else
    SetRegView 32
!endif
    StrCpy $Isolated "0"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/ISOLATED" $1
    ${IfNot} ${Errors}
        StrCpy $Isolated "1"
    ${EndIf}
    Call ValidateIsolation
FunctionEnd

Function ValidateIsolation
    StrCmp $Isolated "1" 0 initialized
    ; Test callers must supply a separate prefix. Never mark the normal
    ; per-user directory as an isolated installation by accident.
    ; NSIS GetFullPathName can return empty for a nonexistent directory.
    ; The Win32 API also resolves . and .. before that directory exists.
    StrCmp $INSTDIR "$LOCALAPPDATA\Programs\CorpusWorkbench" isolated_default
    System::Call 'kernel32::GetFullPathNameW(w "$INSTDIR", i ${NSIS_MAX_STRLEN}, w .r2, p 0)i.r3'
    StrCmp $3 "0" isolated_default
    StrCmp $2 "$LOCALAPPDATA\Programs\CorpusWorkbench" 0 initialized
isolated_default:
    SetErrorLevel 2
    Abort
initialized:
FunctionEnd

Section "Corpus Workbench" Application
    ; Recheck after the directory page as well as before silent installation.
    Call ValidateIsolation
    ; Upgrade only an installation carrying our product/ownership marker. An
    ; isolated run cannot uninstall a production installation or vice versa.
    IfFileExists "$INSTDIR\install-mode.ini" existing_installation check_directory
existing_installation:
    ReadINIStr $0 "$INSTDIR\install-mode.ini" "Installer" "Product"
    StrCmp $0 "CorpusWorkbench" 0 foreign_directory
    ReadINIStr $OldIsolated "$INSTDIR\install-mode.ini" "Installer" "Isolated"
    StrCmp $OldIsolated $Isolated 0 foreign_directory
    IfFileExists "$INSTDIR\Uninstall.exe" 0 foreign_directory
    ClearErrors
    ExecWait '$\"$INSTDIR\Uninstall.exe$\" /S _?=$INSTDIR' $0
    IfErrors upgrade_failed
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
    ClearErrors
    SetOutPath "$INSTDIR"
    !insertmacro InstallOwnedFiles
    IfErrors install_failed
    SetOutPath "$INSTDIR"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Product" "CorpusWorkbench"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Version" "${RELEASE_VERSION}"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Architecture" "${TARGET_ARCH}"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "RuntimeIdentifier" "win-${TARGET_ARCH}"
    WriteINIStr "$INSTDIR\install-mode.ini" "Installer" "Isolated" "$Isolated"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    IfErrors install_failed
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
    IfErrors install_failed
installed:
    SetErrorLevel 0
    Goto installation_done
install_failed:
    MessageBox MB_ICONSTOP "Corpus Workbench could not install all required files or registration. Close the application, check the destination, and try again." /SD IDOK
    SetErrorLevel 5
    Abort
installation_done:
SectionEnd

Function un.onInit
    SetShellVarContext current
!if "${TARGET_ARCH}" == "x64"
    SetRegView 64
!else
    SetRegView 32
!endif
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
    ; A retained unknown file can leave the directory nonempty. It is not an
    ; uninstall failure: exact owned-file deletion was verified by the macro.
    SetErrorLevel 0
SectionEnd
