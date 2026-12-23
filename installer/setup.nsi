Unicode true
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include LogicLib.nsh
!define VER "0.3.2"
!ifndef KB
  !define KB 121000
!endif
!define UK "Software\Microsoft\Windows\CurrentVersion\Uninstall\ShunShou"
Name "順手注音"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES64\ShunShou"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
SetCompressorDictSize 64
BrandingText "順手注音 ${VER}"
VIProductVersion "0.3.2.0"
VIAddVersionKey /LANG=1028 "ProductName" "順手注音"
VIAddVersionKey /LANG=1028 "FileDescription" "順手注音輸入法 安裝程式"
VIAddVersionKey /LANG=1028 "FileVersion" "${VER}"
VIAddVersionKey /LANG=1028 "LegalCopyright" "MIT License"
!define MUI_ICON "../assets/app.ico"
!define MUI_UNICON "../assets/app.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "安裝順手注音 ${VER}"
!define MUI_WELCOMEPAGE_TEXT "安裝後，按 Win＋空白鍵 就能切換到「順手注音」，原本的微軟注音會保留。$\r$\n$\r$\n安裝檔沒有購買數位簽章，所以 Windows 可能會先跳出藍色提醒畫面。$\r$\n$\r$\n已經開著的程式要關掉重開，才會載入新的輸入法。"
!define MUI_FINISHPAGE_TITLE "安裝完成"
!define MUI_FINISHPAGE_TEXT "接下來會打開試打視窗，可以先在裡面試手感。$\r$\n$\r$\n正式使用時：先把要打字的程式關掉重開，再按 Win＋空白鍵 選「順手注音」。$\r$\n$\r$\nAI 功能預設關閉。要用的話，到設定裡填入自己的金鑰。"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "TradChinese"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "需要 64 位元的 Windows 10 或 11。" /SD IDOK
    Abort
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "需要 Windows 10 或 11。" /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

; 使用中的 DLL 無法覆寫，但可以改名；舊檔等重新開機時刪除
!macro PutDll DIR SRC
  SetOutPath "$INSTDIR\${DIR}"
  ${If} ${FileExists} "$INSTDIR\${DIR}\ShunShouTip.dll"
    System::Call "kernel32::GetTickCount()i.r9"
    Rename "$INSTDIR\${DIR}\ShunShouTip.dll" "$INSTDIR\${DIR}\old$9.tmp"
    Delete /REBOOTOK "$INSTDIR\${DIR}\old$9.tmp"
  ${EndIf}
  File "${SRC}"
!macroend

; 移除使用中的檔案：先改名再排定下次開機刪除，免得還沒重開機就重裝時，新檔案在開機時被刪掉
!macro Kill F
  Delete "${F}"
  ${If} ${FileExists} "${F}"
    System::Call "kernel32::GetTickCount()i.r9"
    Rename "${F}" "${F}.$9.old"
    Delete /REBOOTOK "${F}.$9.old"
  ${EndIf}
!macroend

Section "install"
  SetRegView 64
  SetShellVarContext all
  ${If} ${FileExists} "$INSTDIR\ShunShou.exe"
    ExecWait '"$INSTDIR\ShunShou.exe" /quit'
    Sleep 800
  ${EndIf}
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File "../out/ShunShou.exe"
  File /oname=model.dat "${MODEL}"
  File /oname=授權與來源.txt "credits.txt"
  !insertmacro PutDll "x64" "../out/x64/ShunShouTip.dll"
  !insertmacro PutDll "x86" "../out/x86/ShunShouTip.dll"
  ExecWait '"$INSTDIR\ShunShou.exe" /unpend'      ; 取消之前移除時留下的「下次開機刪除」
  SetRebootFlag false        ; 舊檔留到下次開機再刪即可，不必請使用者重開機
  SetOutPath "$INSTDIR"
  ${DisableX64FSRedirection}
  ExecWait '"$WINDIR\System32\regsvr32.exe" /s "$INSTDIR\x64\ShunShouTip.dll"' $0
  ${EnableX64FSRedirection}
  ExecWait '"$WINDIR\SysWOW64\regsvr32.exe" /s "$INSTDIR\x86\ShunShouTip.dll"' $1
  DetailPrint "登錄輸入法：64 位元=$0　32 位元=$1"
  ${If} $0 != 0
    MessageBox MB_ICONEXCLAMATION "輸入法沒有登錄成功（代碼 $0）。$\r$\n可能是公司電腦的安全性原則或防毒軟體擋住了。試打視窗仍然可以使用。" /SD IDOK
  ${EndIf}
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "ShunShou" '"$INSTDIR\ShunShou.exe" /background'
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\順手注音"
  CreateShortCut "$SMPROGRAMS\順手注音\順手注音 設定.lnk" "$INSTDIR\ShunShou.exe" "/settings"
  CreateShortCut "$SMPROGRAMS\順手注音\順手注音 試打.lnk" "$INSTDIR\ShunShou.exe" "/tryout"
  CreateShortCut "$SMPROGRAMS\順手注音\移除順手注音.lnk" "$INSTDIR\uninstall.exe"
  CreateShortCut "$INSTDIR\first.lnk" "$INSTDIR\ShunShou.exe" "/enable /firstrun"
  WriteRegStr HKLM "${UK}" "DisplayName" "順手注音輸入法"
  WriteRegStr HKLM "${UK}" "DisplayVersion" "${VER}"
  WriteRegStr HKLM "${UK}" "DisplayIcon" "$INSTDIR\ShunShou.exe"
  WriteRegStr HKLM "${UK}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UK}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UK}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UK}" "EstimatedSize" ${KB}
  WriteRegDWORD HKLM "${UK}" "NoModify" 1
  WriteRegDWORD HKLM "${UK}" "NoRepair" 1
  ; 透過檔案總管啟動，讓背景程式以一般權限執行
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\first.lnk"'
SectionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  ExecWait '"$INSTDIR\ShunShou.exe" /quit'
  ExecWait '"$INSTDIR\ShunShou.exe" /disable'
  Sleep 500
  ${DisableX64FSRedirection}
  ExecWait '"$WINDIR\System32\regsvr32.exe" /u /s "$INSTDIR\x64\ShunShouTip.dll"'
  ${EnableX64FSRedirection}
  ExecWait '"$WINDIR\SysWOW64\regsvr32.exe" /u /s "$INSTDIR\x86\ShunShouTip.dll"'
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "ShunShou"
  DeleteRegKey HKLM "${UK}"
  RMDir /r "$SMPROGRAMS\順手注音"
  !insertmacro Kill "$INSTDIR\x64\ShunShouTip.dll"
  !insertmacro Kill "$INSTDIR\x86\ShunShouTip.dll"
  Delete /REBOOTOK "$INSTDIR\x64\*.tmp"
  Delete /REBOOTOK "$INSTDIR\x86\*.tmp"
  RMDir /REBOOTOK "$INSTDIR\x64"
  RMDir /REBOOTOK "$INSTDIR\x86"
  !insertmacro Kill "$INSTDIR\ShunShou.exe"
  Delete "$INSTDIR\model.dat"
  Delete "$INSTDIR\授權與來源.txt"
  Delete "$INSTDIR\first.lnk"
  Delete "$INSTDIR\uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  DeleteRegKey HKCU "Software\ShunShou"
  SetShellVarContext current
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "要一併刪除學習資料和設定（包含 API 金鑰）嗎？$\r$\n選「否」的話，之後重裝會接續使用。" /SD IDNO IDNO keep
    RMDir /r "$APPDATA\ShunShou"
  keep:
SectionEnd
