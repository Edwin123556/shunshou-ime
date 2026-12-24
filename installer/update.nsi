Unicode true
; 更新包：不需要管理者權限。新版背景程式裝在使用者自己的資料夾，原本安裝的檔案不動，移除後會回到原本的版本
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include LogicLib.nsh
!include WordFunc.nsh
!define VER "0.4.2"
!define BASE "Software\Microsoft\Windows\CurrentVersion\Uninstall\ShunShou"
!define UK "Software\Microsoft\Windows\CurrentVersion\Uninstall\ShunShouUpdate"
!define RUNK "Software\Microsoft\Windows\CurrentVersion\Run"
!ifndef KB
  !define KB 70000
!endif
Name "順手注音 更新"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\ShunShou"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 64
BrandingText "順手注音 更新 ${VER}"
VIProductVersion "0.4.2.0"
VIAddVersionKey /LANG=1028 "ProductName" "順手注音"
VIAddVersionKey /LANG=1028 "FileDescription" "順手注音 更新包（不需管理者權限）"
VIAddVersionKey /LANG=1028 "FileVersion" "${VER}"
VIAddVersionKey /LANG=1028 "LegalCopyright" "MIT License"
!define MUI_ICON "../assets/app.ico"
!define MUI_UNICON "../assets/app.ico"
!define MUI_WELCOMEPAGE_TITLE "把順手注音更新到 ${VER}"
!define MUI_WELCOMEPAGE_TEXT "不需要管理者權限，也不用重開機。$\r$\n$\r$\n新版會裝在你自己的使用者資料夾，原本安裝的版本留著當備援。設定、金鑰和學過的字都會保留。$\r$\n$\r$\n想退回原本的版本，到「設定 → 應用程式」移除「順手注音 更新」就好。$\r$\n$\r$\n如果公司規定軟體要由 IT 更新，請先問過 IT。"
!define MUI_FINISHPAGE_TITLE "更新完成"
!define MUI_FINISHPAGE_TEXT "可以直接繼續打字，不用重開機。$\r$\n$\r$\n如果某個程式突然打不出中文，把那個程式關掉重開就好。$\r$\n$\r$\n滑鼠移到右下角的順手注音圖示上，看到 ${VER} 就是新版。$\r$\n$\r$\n這一版新增：選字時按 → 展開全頁；按 Ctrl + Alt + , 打開全頁符號表；打代號再按 Tab，就能帶出地址、電話等固定常用語。"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "TradChinese"

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "需要 64 位元的 Windows 10 或 11。" /SD IDOK
    Abort
  ${EndIf}
  SetRegView 64
  ReadRegStr $0 HKLM "${BASE}" "DisplayVersion"
  ${If} $0 == ""
    MessageBox MB_ICONSTOP "這是更新包，要先安裝過順手注音才能用。$\r$\n這台電腦沒有找到，請改用安裝版。" /SD IDOK
    Abort
  ${EndIf}
  ${VersionCompare} $0 "${VER}" $1
  ${If} $1 != 2
    MessageBox MB_ICONINFORMATION "這台電腦安裝的已經是 $0，不需要更新。" /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section "install"
  SetRegView 64
  SetShellVarContext current
  ; 之前裝過更新包：先請它存檔結束，才能覆蓋
  ${If} ${FileExists} "$INSTDIR\ShunShou.exe"
    ExecWait '"$INSTDIR\ShunShou.exe" /quit'
    Sleep 500
  ${EndIf}
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File "../out/ShunShou.exe"
  File /oname=model.dat "${MODEL}"
  File /oname=授權與來源.txt "credits.txt"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortCut "$SMPROGRAMS\順手注音 新版設定.lnk" "$INSTDIR\ShunShou.exe" "/settings"      ; 公司若停用開機自動啟動，點這個也能換到新版
  WriteRegStr HKCU "${RUNK}" "ShunShouUpdate" '"$INSTDIR\ShunShou.exe" /background'
  WriteRegStr HKCU "${UK}" "DisplayName" "順手注音 更新"
  WriteRegStr HKCU "${UK}" "DisplayVersion" "${VER}"
  WriteRegStr HKCU "${UK}" "DisplayIcon" "$INSTDIR\ShunShou.exe"
  WriteRegStr HKCU "${UK}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UK}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UK}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UK}" "EstimatedSize" ${KB}
  WriteRegDWORD HKCU "${UK}" "NoModify" 1
  WriteRegDWORD HKCU "${UK}" "NoRepair" 1
  ; 新版啟動後，會請還在執行的舊版存檔結束，再由新版接手
  ClearErrors
  Exec '"$INSTDIR\ShunShou.exe" /background'
  ${If} ${Errors}
    DeleteRegValue HKCU "${RUNK}" "ShunShouUpdate"
    MessageBox MB_ICONEXCLAMATION "這台電腦不允許執行新版程式，可能是公司的安全性設定。$\r$\n原本的版本不受影響，可以照常使用；要更新請找 IT 協助。" /SD IDOK
  ${EndIf}
SectionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext current
  ExecWait '"$INSTDIR\ShunShou.exe" /quit'
  Sleep 500
  DeleteRegValue HKCU "${RUNK}" "ShunShouUpdate"
  DeleteRegKey HKCU "${UK}"
  Delete "$SMPROGRAMS\順手注音 新版設定.lnk"
  StrCpy $1 0
  ${DoWhile} $1 < 20
    Delete "$INSTDIR\ShunShou.exe"
    ${IfNot} ${FileExists} "$INSTDIR\ShunShou.exe"
      ${ExitDo}
    ${EndIf}
    Sleep 500
    IntOp $1 $1 + 1
  ${Loop}
  Delete "$INSTDIR\model.dat"
  Delete "$INSTDIR\授權與來源.txt"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  ; 回到原本安裝的版本
  ReadRegStr $0 HKLM "${BASE}" "InstallLocation"
  ${If} ${FileExists} "$0\ShunShou.exe"
    Exec '"$0\ShunShou.exe" /background'
  ${EndIf}
SectionEnd
