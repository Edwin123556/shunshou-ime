Unicode true
; 免管理員權限的試打版：解到使用者資料夾後直接開啟試打視窗
Name "順手注音 試打版"
OutFile "${OUT}"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 64
SilentInstall silent
Icon "../assets/app.ico"
VIProductVersion "0.4.1.0"
VIAddVersionKey "ProductName" "順手注音 試打版"
VIAddVersionKey "FileDescription" "順手注音 試打版（免安裝）"
VIAddVersionKey "FileVersion" "0.4.1"
VIAddVersionKey "LegalCopyright" "MIT License"
Section
  InitPluginsDir
  SetOutPath "$LOCALAPPDATA\ShunShouTry"
  SetOverwrite try
  File "../out/ShunShou.exe"
  File /oname=model.dat "${MODEL}"
  File /oname=授權與來源.txt "credits.txt"
  FileOpen $0 "$LOCALAPPDATA\ShunShouTry\portable.txt" w
  FileWrite $0 "portable"
  FileClose $0
  Exec '"$LOCALAPPDATA\ShunShouTry\ShunShou.exe" /tryout'
SectionEnd
