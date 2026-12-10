; The EndBullet installer for Windows (NSIS 3). packaging/windows/build.sh runs it:
;     makensis -DVERSION=0.1.0 -DVERSION4=0.1.0.0 -DSTAGE=<program folder> -DOUTFILE=<setup.exe> installer.nsi
; It installs for the current user only (no administrator rights needed), into
; %LOCALAPPDATA%\Programs\EndBullet, with Start menu shortcuts, an optional desktop shortcut,
; and an uninstaller listed in Windows' "Installed apps".

Unicode true
SetCompressor /SOLID lzma
!include "MUI2.nsh"

!ifndef VERSION
  !define VERSION "dev"
!endif
!ifndef VERSION4
  !define VERSION4 "0.0.0.0"
!endif
!define APP      "EndBullet"
!define EDITOR   "EndBullet Editor"
!define UNINST   "Software\Microsoft\Windows\CurrentVersion\Uninstall\EndBullet"

Name "${EDITOR} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${APP}"
InstallDirRegKey HKCU "Software\${APP}" "InstallDir"
RequestExecutionLevel user
ShowInstDetails nevershow

VIProductVersion "${VERSION4}"
VIAddVersionKey "ProductName" "${EDITOR}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${EDITOR} installer"
VIAddVersionKey "LegalCopyright" "Mozilla Public License 2.0"

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "This installs ${EDITOR} ${VERSION} for you on this computer.$\r$\n$\r$\nIt does not need administrator rights, and you can remove it any time from Windows Settings > Apps.$\r$\n$\r$\nClick Next to continue."
!define MUI_FINISHPAGE_RUN "$INSTDIR\ebeditor.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start ${EDITOR}"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\Getting-Started.html"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Open the Getting Started guide"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "${EDITOR}" SecMain
  SectionIn RO
  ; a reinstall over an older version starts clean, so no old file is left behind
  RMDir /r "$INSTDIR\direct3d"
  RMDir /r "$INSTDIR\player"
  RMDir /r "$INSTDIR\templates"
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*.*"

  CreateDirectory "$SMPROGRAMS\${APP}"
  CreateShortcut "$SMPROGRAMS\${APP}\${EDITOR}.lnk" "$INSTDIR\ebeditor.exe"
  CreateShortcut "$SMPROGRAMS\${APP}\${EDITOR} (Direct3D).lnk" "$INSTDIR\direct3d\ebeditor.exe"
  CreateShortcut "$SMPROGRAMS\${APP}\Getting Started.lnk" "$INSTDIR\Getting-Started.html"
  CreateShortcut "$SMPROGRAMS\${APP}\Uninstall ${APP}.lnk" "$INSTDIR\Uninstall.exe"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\${APP}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "DisplayName" "${EDITOR}"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST}" "Publisher" "EndBullet"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\ebeditor.exe"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINST}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
SectionEnd

Section "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\${EDITOR}.lnk" "$INSTDIR\ebeditor.exe"
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "The editor, the engine, the built-in game and the Getting Started guide."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "A shortcut to the editor on your desktop."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

; Removes what the installer put there. Projects are elsewhere (Documents, by default) and the
; editor's settings in %APPDATA%\EndBulletEditor are kept.
Section "Uninstall"
  Delete "$DESKTOP\${EDITOR}.lnk"
  RMDir /r "$SMPROGRAMS\${APP}"
  RMDir /r "$INSTDIR\direct3d"
  RMDir /r "$INSTDIR\player"
  RMDir /r "$INSTDIR\templates"
  Delete "$INSTDIR\ebeditor.exe"
  Delete "$INSTDIR\ebgame.dll"
  Delete "$INSTDIR\libebengine.dll"
  Delete "$INSTDIR\Lua-API.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\Inter-Font-License.txt"
  Delete "$INSTDIR\Getting-Started.html"
  Delete "$INSTDIR\Getting-Started.pdf"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINST}"
  DeleteRegKey HKCU "Software\${APP}"
SectionEnd
