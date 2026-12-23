#!/bin/bash
# 從清好的語料重建詞庫 model.dat：build_all.sh 語料資料夾 詞典資料夾 工作資料夾 kenlm的lmplz 輸出.dat
# 語料資料夾要有 ptt archive drcd wiki tech tech2 .txt（tools/clean_corpus.py 產生）；詞典資料夾要有 lexicon.tsv words.txt open.tsv（tools/build_lexicon.py、tools/opengram_to_tw.py 產生）
set -e; C=$(realpath "$1"); D=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); L=$(realpath "$4"); O=$(realpath -m "$5"); cd "$(dirname "$0")/.."; mkdir -p $W/bin $W/seg $W/tmp
for t in segment mixlm build_model; do [ $W/bin/$t -nt tools/$t.cpp ] || g++ -std=c++17 -O3 -march=native -o $W/bin/$t tools/$t.cpp; done
for t in pairs addpairs; do g++ -std=c++17 -O3 -march=native -o $W/bin/$t tools/$t.cpp engine/*.cpp; done
python3 tools/altreads.py $D/lexicon.tsv data/altreads.txt $W/lexicon.tsv ${CW:-2.0} ${CS:-5.0}
[ -f $W/seg/tech2.txt ] || $W/bin/segment $D/words.txt $W/seg 4 $C/ptt.txt $C/archive.txt $C/drcd.txt $C/wiki.txt $C/tech.txt $C/tech2.txt
lm(){ [ -f $W/$1.arpa ] && return; local o=$1 p=$2; shift 2; (cd $W/seg; cat "$@") | $L -o 3 -S 35% -T $W/tmp/ --prune $p --discount_fallback --skip_symbols > $W/$o.arpa 2>/dev/null; }
lm conv "${PC:-0 1 1}" ptt.txt archive.txt; lm wiki "${PW:-0 2 2}" wiki.txt drcd.txt; lm tech "0 0 1" tech.txt tech2.txt
$W/bin/mixlm $W/mix.arpa 0 ${LC:-0.6} $W/conv.arpa ${LW:-0.2} $W/wiki.arpa 0.1 $W/tech.arpa 0.1 $D/${OG:-open2.tsv} 2>/dev/null
$W/bin/build_model $W/lexicon.tsv $D/words.txt $W/mix.arpa $W/base.dat 2>/dev/null
NMIN=10 GAP=4 $W/bin/pairs $W/base.dat $W/pairs.bin 1.2 $W/seg/ptt.txt $W/seg/archive.txt $W/seg/drcd.txt $W/seg/wiki.txt $W/seg/tech.txt $W/seg/tech2.txt
$W/bin/addpairs $W/base.dat $W/pairs.bin "$O" ${CUT:-0.35} ${CUT2:-0}; ls -la "$O"
