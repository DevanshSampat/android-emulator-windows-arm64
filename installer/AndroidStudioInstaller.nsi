; ============================================================================
; Android Studio 2026.2.3 (Windows ARM64) NSIS Setup Script
; Built for Windows on ARM (Snapdragon X Elite / X Plus / ARM64 PCs)
; Includes Native ARM64 Layoutlib, Compose Previews & Robolectric Pre-Configured
; Unofficial, independent build. Not affiliated with Google.
; Includes the Windows ARM64 Android Emulator (WHPX) & Native Robolectric Runtime
; ============================================================================

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

; General Configuration
Name "Android Studio"
Caption "Android Studio 2026.2.3 for Windows ARM64 (Unofficial) Setup"
OutFile "AndroidStudio-2026.2.3-Windows-ARM64-Setup.exe"
InstallDir "$PROGRAMFILES64\Android\Android Studio"
InstallDirRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\App Paths\studio64.exe" "Path"
!ifdef TESTBUILD
  ; Payload test only: unprivileged, and never touches the real SDK or user Gradle dir.
  RequestExecutionLevel user
  !define SDK_ROOT "$INSTDIR\test-sdk"
  !define GRADLE_INIT_DIR "$INSTDIR\test-gradle\init.d"
!else
  RequestExecutionLevel admin
  !define SDK_ROOT "$LOCALAPPDATA\Android\Sdk"
  !define GRADLE_INIT_DIR "$PROFILE\.gradle\init.d"
!endif

; Fast solid zlib container compression (studio.7z is already LZMA-compressed)
SetCompressor /SOLID zlib

; Branding Icons
!define MUI_ICON "../android-studio-dist/android-studio/bin/studio.ico"
!define MUI_UNICON "../android-studio-dist/android-studio/bin/studio.ico"
!define MUI_ABORTWARNING

; ============================================================================
; Wizard Pages
; ============================================================================
; Welcome page
!define MUI_WELCOMEPAGE_TITLE "Android Studio Setup for Windows ARM64 (Unofficial)"
!define MUI_WELCOMEPAGE_TEXT "This wizard installs an unofficial, independent Windows ARM64 build of Android Studio 2026.2.3 and an Android Emulator.$\r$\n$\r$\nThis project is not made, endorsed or supported by Google."
!insertmacro MUI_PAGE_WELCOME

; License page
!insertmacro MUI_PAGE_LICENSE "../android-studio-dist/android-studio/LICENSE.txt"

; Directory selection
!insertmacro MUI_PAGE_DIRECTORY

; Installation files
!insertmacro MUI_PAGE_INSTFILES

; Finish page
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\studio64.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start Android Studio"
!define MUI_FINISHPAGE_LINK "Android Studio for Windows ARM64 releases"
!define MUI_FINISHPAGE_LINK_LOCATION "https://github.com/DevanshSampat/android-studio-arm64-releases"
!insertmacro MUI_PAGE_FINISH

; Uninstaller Pages
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

; Language
!insertmacro MUI_LANGUAGE "English"

; ============================================================================
; Initialization
; ============================================================================
Function .onInit
  SetShellVarContext all
  SetRegView 64
  ; The remembered location is the App Paths "Path" value, which is <install>\bin, and an
  ; install made from that value is one level deeper still. Always start from the root.
  rootLoop:
    ${GetFileName} "$INSTDIR" $0
    StrCmp $0 "bin" 0 rootDone
    ${GetParent} "$INSTDIR" $INSTDIR
    Goto rootLoop
  rootDone:
FunctionEnd

Function un.onInit
  SetShellVarContext all
  SetRegView 64
FunctionEnd

; ============================================================================
; Installer Section
; ============================================================================
Section "Android Studio Core" SecCore
  SectionIn RO ; Mandatory
  
  SetShellVarContext all
  SetRegView 64
  
  SetOutPath "$INSTDIR"
  
  ; Remove the copy earlier installers nested in bin when installing over an existing Studio.
  ${If} ${FileExists} "$INSTDIR\bin\bin\studio64.exe"
    DetailPrint "Removing nested installation..."
    RMDir /r "$INSTDIR\bin\bin"
    RMDir /r "$INSTDIR\bin\jbr"
    RMDir /r "$INSTDIR\bin\lib"
    RMDir /r "$INSTDIR\bin\license"
    RMDir /r "$INSTDIR\bin\modules"
    RMDir /r "$INSTDIR\bin\plugins"
    Delete "$INSTDIR\bin\uninstall.exe"
    Delete "$INSTDIR\bin\LICENSE.txt"
    Delete "$INSTDIR\bin\NOTICE.txt"
    Delete "$INSTDIR\bin\build.txt"
    Delete "$INSTDIR\bin\product-info.json"
  ${EndIf}

  ; Installing over another version: files that version had and this one lacks would stay
  ; behind, and stale jars in lib or plugins break start-up. product-info.json shows the folder
  ; is an Android Studio install; only its program folders are removed (settings live in AppData).
  ${If} ${FileExists} "$INSTDIR\product-info.json"
  ${AndIf} ${FileExists} "$INSTDIR\bin\studio64.exe"
    studio_running_check:
    ClearErrors
    Rename "$INSTDIR\bin\studio64.exe" "$INSTDIR\bin\studio64.exe.setupcheck"
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Android Studio is running from $INSTDIR. Close it, then choose Retry." IDRETRY studio_running_check
      Abort
    ${EndIf}
    Rename "$INSTDIR\bin\studio64.exe.setupcheck" "$INSTDIR\bin\studio64.exe"
    DetailPrint "Removing the previous Android Studio version..."
    RMDir /r "$INSTDIR\bin"
    RMDir /r "$INSTDIR\jbr"
    RMDir /r "$INSTDIR\lib"
    RMDir /r "$INSTDIR\license"
    RMDir /r "$INSTDIR\modules"
    RMDir /r "$INSTDIR\plugins"
    Delete "$INSTDIR\product-info.json"
    Delete "$INSTDIR\build.txt"
    Delete "$INSTDIR\LICENSE.txt"
    Delete "$INSTDIR\NOTICE.txt"
  ${EndIf}

  ; Write uninstaller binary into target installation directory
  WriteUninstaller "$INSTDIR\uninstall.exe"
  
  ; Extract native ARM64 unpacker tools to secure temporary directory
  InitPluginsDir
  SetCompress off
  SetOutPath "$PLUGINSDIR"
  File "arm64_7z/7z.exe"
  File "arm64_7z/7z.dll"
  File "studio.7z"
  File "emulator.7z"
  File "skins.7z"
  SetCompress auto
  
  DetailPrint "Extracting Android Studio 2026.2.3 ARM64 distribution..."
  DetailPrint "Installation path: $INSTDIR"
  
  ; Execute multi-threaded native ARM64 7-zip decompression directly to $INSTDIR
  nsExec::ExecToLog '"$PLUGINSDIR\7z.exe" x -y -o"$INSTDIR" "$PLUGINSDIR\studio.7z"'
  Pop $0
  
  ${If} $0 != 0
    MessageBox MB_OK|MB_ICONSTOP "Extraction failed with exit code $0. Please ensure you have at least 6 GB free disk space."
    Abort
  ${EndIf}
  
  ; ==========================================================================
  ; Android Emulator for Windows ARM64, into the SDK Android Studio uses by default
  ; ==========================================================================
  SetShellVarContext current
  DetailPrint "Installing Android Emulator to ${SDK_ROOT}\emulator..."
  CreateDirectory "${SDK_ROOT}\emulator"
  nsExec::ExecToLog '"$PLUGINSDIR\7z.exe" x -y -o"${SDK_ROOT}\emulator" "$PLUGINSDIR\emulator.7z"'
  Pop $0
  ${If} $0 != 0
    MessageBox MB_OK|MB_ICONSTOP "Android Emulator extraction failed with exit code $0."
    Abort
  ${EndIf}

  ; Native Windows ARM64 Robolectric runtime hook for Gradle unit tests
  ${If} ${FileExists} "${SDK_ROOT}\emulator\robolectric-arm64\android-studio-arm64-robolectric.init.gradle"
    DetailPrint "Configuring native ARM64 Robolectric support for Gradle..."
    FileOpen $2 "${SDK_ROOT}\emulator\robolectric-arm64\studio-install-dir.txt" w
    FileWrite $2 "$INSTDIR"
    FileClose $2
    CreateDirectory "${GRADLE_INIT_DIR}"
    CopyFiles /SILENT "${SDK_ROOT}\emulator\robolectric-arm64\android-studio-arm64-robolectric.init.gradle" "${GRADLE_INIT_DIR}\android-studio-arm64-robolectric.init.gradle"
  ${ElseIf} ${FileExists} "$INSTDIR\plugins\robolectric-arm64\android-studio-arm64-robolectric.init.gradle"
    DetailPrint "Configuring native ARM64 Robolectric support for Gradle..."
    CreateDirectory "${GRADLE_INIT_DIR}"
    CopyFiles /SILENT "$INSTDIR\plugins\robolectric-arm64\android-studio-arm64-robolectric.init.gradle" "${GRADLE_INIT_DIR}\android-studio-arm64-robolectric.init.gradle"
  ${EndIf}
  SetShellVarContext all

  ; Device frames. Studio's WebP decoder is x64 only and cannot load on ARM64, so studio.7z
  ; carries them as PNG data under their .webp names. Skins Studio already copied into an SDK
  ; are repaired from skins.7z.
  SetShellVarContext current
  ${If} ${FileExists} "${SDK_ROOT}\skins\*.*"
    nsExec::ExecToLog '"$PLUGINSDIR\7z.exe" x -y -o"${SDK_ROOT}\skins" "$PLUGINSDIR\skins.7z"'
    Pop $0
  ${EndIf}
  SetShellVarContext all

  ; Updates come from this project's releases, not Google's update feed.
  DetailPrint "Disabling Android Studio update checks..."
  FileOpen $1 "$INSTDIR\bin\idea.properties" a
  FileSeek $1 0 END
  FileWrite $1 "$\r$\n# Updates are published at github.com/DevanshSampat/android-studio-arm64-releases$\r$\nide.no.platform.update=true$\r$\n"
  FileClose $1

!ifndef TESTBUILD
  ; The emulator runs on Windows Hypervisor Platform.
  DetailPrint "Enabling Windows Hypervisor Platform..."
  nsExec::ExecToLog '"$WINDIR\sysnative\dism.exe" /online /enable-feature /featurename:HypervisorPlatform /all /norestart'
  Pop $0
  ${If} $0 == 3010
    SetRebootFlag true
  ${ElseIf} $0 != 0
    MessageBox MB_OK|MB_ICONEXCLAMATION "Could not enable Windows Hypervisor Platform (code $0). Turn it on under Windows Features before starting an emulator."
  ${EndIf}
!endif

  DetailPrint "All files extracted and verified successfully!"
  
  ; Set working directory for shortcuts
  SetOutPath "$INSTDIR\bin"
  
!ifndef TESTBUILD
  ; ==========================================================================
  ; 1. Start Menu & Desktop Shortcuts (All Users - C:\ProgramData)
  ; ==========================================================================
  SetShellVarContext all
  DetailPrint "Registering Start Menu shortcuts (All Users)..."
  CreateDirectory "$SMPROGRAMS"
  ; Primary top-level shortcut indexed directly by Windows Search
  CreateShortcut "$SMPROGRAMS\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  
  ; Subfolder shortcut
  CreateDirectory "$SMPROGRAMS\Android Studio"
  CreateShortcut "$SMPROGRAMS\Android Studio\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  CreateShortcut "$SMPROGRAMS\Android Studio\Uninstall Android Studio.lnk" "$INSTDIR\uninstall.exe" "" "" 0 "" "" "Uninstall Android Studio"
  
  ; Desktop shortcut (Public Desktop)
  CreateShortcut "$DESKTOP\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  
  ; ==========================================================================
  ; 2. Current User Shortcuts (AppData / Roaming / User Desktop)
  ; ==========================================================================
  SetShellVarContext current
  DetailPrint "Registering Start Menu shortcuts (Current User)..."
  CreateDirectory "$SMPROGRAMS"
  CreateShortcut "$SMPROGRAMS\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  CreateDirectory "$SMPROGRAMS\Android Studio"
  CreateShortcut "$SMPROGRAMS\Android Studio\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  CreateShortcut "$DESKTOP\Android Studio.lnk" "$INSTDIR\bin\studio64.exe" "" "$INSTDIR\bin\studio.ico" 0 "" "" "Android Studio"
  
  ; Restore all-users context
  SetShellVarContext all
  
!endif

  ; ==========================================================================
  ; 3. Windows App Paths Registration (Search & Run Dialog)
  ; ==========================================================================
  DetailPrint "Registering Windows App Paths & System Capabilities..."
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio64.exe" "" "$INSTDIR\bin\studio64.exe"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio64.exe" "Path" "$INSTDIR\bin"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio.exe" "" "$INSTDIR\bin\studio64.exe"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio.exe" "Path" "$INSTDIR\bin"
  
  ; ==========================================================================
  ; 4. Windows Application Capabilities & RegisteredApplications
  ; ==========================================================================
  WriteRegStr HKLM "SOFTWARE\Classes\Applications\studio64.exe" "FriendlyAppName" "Android Studio"
  WriteRegStr HKLM "SOFTWARE\Classes\Applications\studio64.exe" "ApplicationCompany" "Devansh Sampat"
  WriteRegStr HKLM "SOFTWARE\Classes\Applications\studio64.exe\DefaultIcon" "" "$INSTDIR\bin\studio.ico,0"
  WriteRegStr HKLM "SOFTWARE\Classes\Applications\studio64.exe\shell\open\command" "" '"$INSTDIR\bin\studio64.exe" "%1"'
  
  WriteRegStr HKLM "SOFTWARE\Android\Android Studio\Capabilities" "ApplicationName" "Android Studio"
  WriteRegStr HKLM "SOFTWARE\Android\Android Studio\Capabilities" "ApplicationDescription" "Android Studio IDE"
  WriteRegStr HKLM "SOFTWARE\Android\Android Studio\Capabilities" "ApplicationIcon" "$INSTDIR\bin\studio.ico,0"
  WriteRegStr HKLM "SOFTWARE\RegisteredApplications" "Android Studio" "SOFTWARE\Android\Android Studio\Capabilities"
  
  ; ==========================================================================
  ; 5. Native 64-bit Windows Installed Apps (Control Panel / Settings)
  ; ==========================================================================
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "DisplayName" "Android Studio"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "DisplayVersion" "2026.2.3"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "Publisher" "Devansh Sampat"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "DisplayIcon" "$INSTDIR\bin\studio.ico,0"
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "NoModify" 1
  WriteRegDWORD HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "NoRepair" 1
  WriteRegDWORD HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64" "EstimatedSize" 3630000 ; ~3.5 GB
  
  ; ==========================================================================
  ; 6. Refresh Windows Explorer & Search Indexer Cache
  ; ==========================================================================
  DetailPrint "Updating Windows Shell & Search index..."
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
SectionEnd

; ============================================================================
; Uninstaller Section
; ============================================================================
Section "Uninstall"
  SetShellVarContext all
  SetRegView 64
  
  ; Remove All Users Shortcuts
  Delete "$SMPROGRAMS\Android Studio.lnk"
  Delete "$SMPROGRAMS\Android Studio\Android Studio.lnk"
  Delete "$SMPROGRAMS\Android Studio\Uninstall Android Studio.lnk"
  RMDir "$SMPROGRAMS\Android Studio"
  Delete "$DESKTOP\Android Studio.lnk"
  
  ; Remove Current User Shortcuts
  SetShellVarContext current
  Delete "$SMPROGRAMS\Android Studio.lnk"
  Delete "$SMPROGRAMS\Android Studio\Android Studio.lnk"
  RMDir "$SMPROGRAMS\Android Studio"
  Delete "$DESKTOP\Android Studio.lnk"
  SetShellVarContext all
  
  ; Remove Registry Keys
  DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio64.exe"
  DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\studio.exe"
  DeleteRegKey HKLM "SOFTWARE\Classes\Applications\studio64.exe"
  DeleteRegValue HKLM "SOFTWARE\RegisteredApplications" "Android Studio"
  DeleteRegKey HKLM "SOFTWARE\Android\Android Studio"
  DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AndroidStudioARM64"
  
  ; Remove the bundled emulator and Gradle Robolectric hook; never the SDK, its system images or the user's AVDs.
  SetShellVarContext current
  ${If} ${FileExists} "$LOCALAPPDATA\Android\Sdk\emulator\whpx_bridge\*.*"
    RMDir /r "$LOCALAPPDATA\Android\Sdk\emulator"
  ${EndIf}
  Delete "$PROFILE\.gradle\init.d\android-studio-arm64-robolectric.init.gradle"
  SetShellVarContext all

  ; Remove Installation Files
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\jbr"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\license"
  RMDir /r "$INSTDIR\modules"
  RMDir /r "$INSTDIR\plugins"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\NOTICE.txt"
  Delete "$INSTDIR\build.txt"
  Delete "$INSTDIR\product-info.json"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  
  ; Refresh Shell
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
SectionEnd
