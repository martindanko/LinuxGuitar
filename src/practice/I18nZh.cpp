// Chinese translations of practice-module strings.
#include "common/I18n.h"
#include "practice/Practice.h"

namespace gs {

void registerPracticeTranslations() {
    static const TrPair kZh[] = {
        // judgeName()
        {"Perfect", "完美"},
        {"Good", "很好"},
        {"OK", "还行"},
        {"Wrong note", "音不对"},
        {"Missed", "漏掉了"},
        // Lead.cpp: the pitch trail
        {"no bend heard \xc2\xb7 push the string up", "没听到推弦 \xc2\xb7 把弦往上推"},
        {"bend reached %d%% \xc2\xb7 aim a little higher", "推到了 %d%% \xc2\xb7 再推高一点"},
        {"bend went to %d%% \xc2\xb7 ease off a little", "推到了 %d%% \xc2\xb7 稍微放松一点"},
        {"bend on pitch", "推弦音准"},
        {"vibrato: hardly any yet \xc2\xb7 rock the string gently", "揉弦: 几乎没有 \xc2\xb7 轻轻来回推动琴弦"},
        {"even", "均匀"},
        {"uneven", "不均匀"},
        {"narrow", "幅度小"},
        {"\xc2\xbc tone", "\xc2\xbc 音"},
        {"\xc2\xbd tone", "\xc2\xbd 音"},
        {"wide", "幅度大"},
        {"vibrato: %s, %s", "揉弦: %s, %s"},
    };
    addTranslations(kZh);
}

}  // namespace gs
