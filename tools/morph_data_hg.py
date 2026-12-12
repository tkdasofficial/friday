#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Curated Hinglish (Romanized Hindi + code-switched EN/HI) Morphology data for FRIDAY Expansion v1."""

# HG_NOUN_DECLENSIONS: (lemma, native_devanagari, gender, lemma_alts, forms)
# Each form: (morph_type, morph_category, morpheme, suffix, inflected, alts, features, is_irreg, infl_type, rule, example)
HG_NOUN_DECLENSIONS = [
    ("ladka", "लड़का", "masc", ["larka"], [
        ("inflection", "plural_direct", "-e", "-e", "ladke", ["larke"], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Do ladke cricket khel rahe hain."),
        ("declension", "oblique_singular", "-e", "-e", "ladke", ["larke"], "pos=noun;gender=masc;number=sg;case=oblique", False, "stem_change", "a_ending_masc_obl_sg: a->e", "Us ladke ne book padhi."),
        ("declension", "oblique_plural", "-on", "-on", "ladkon", ["larkon"], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Sabhi ladkon ko time par aana chahiye."),
        ("inflection", "gender_feminine", "-i", "-i", "ladki", ["larki", "ladkii"], "pos=noun;gender=fem;number=sg;case=direct", False, "stem_change", "gender_pair: ladka->ladki (a->i)", "Woh ladki coding mein bahut fast hai."),
    ]),
    ("ladki", "लड़की", "fem", ["larki", "ladkii"], [
        ("inflection", "plural_direct", "-yan", "-iyan", "ladkiyan", ["ladkiya", "ladkiyaan", "larkiyan"], "pos=noun;gender=fem;number=plural;case=direct", False, "stem_change", "i_ending_fem_pl: i->iyan", "Sab ladkiyan class mein baithi hain."),
        ("declension", "oblique_plural", "-yon", "-iyon", "ladkiyon", ["larkiyon", "ladkiyoon"], "pos=noun;gender=fem;number=plural;case=oblique", False, "stem_change", "i_ending_fem_obl_pl: i->iyon", "Ladkiyon ne accha project banaya."),
    ]),
    ("beta", "बेटा", "masc", ["betaa"], [
        ("inflection", "plural_direct", "-e", "-e", "bete", [], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Unke dono bete school jaate hain."),
        ("declension", "oblique_plural", "-on", "-on", "beton", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Beton ne parents ki help ki."),
        ("inflection", "gender_feminine", "-i", "-i", "beti", ["betii"], "pos=noun;gender=fem;number=sg;case=direct", False, "stem_change", "gender_pair: beta->beti (a->i)", "Unki beti engineer hai."),
    ]),
    ("beti", "बेटी", "fem", ["betii"], [
        ("inflection", "plural_direct", "-yan", "-iyan", "betiyan", ["betiya", "betiyaan"], "pos=noun;gender=fem;number=plural;case=direct", False, "stem_change", "i_ending_fem_pl: i->iyan", "Betiyan har field mein aage hain."),
        ("declension", "oblique_plural", "-yon", "-iyon", "betiyon", [], "pos=noun;gender=fem;number=plural;case=oblique", False, "stem_change", "i_ending_fem_obl_pl: i->iyon", "Betiyon ko barabar chance milna chahiye."),
    ]),
    ("bachcha", "बच्चा", "masc", ["bacha", "baccha"], [
        ("inflection", "plural_direct", "-e", "-e", "bachche", ["bache", "bacche"], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Bachche park mein khel rahe hain."),
        ("declension", "oblique_plural", "-on", "-on", "bachchon", ["bachon", "bacchon"], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Bachchon ke liye yeh story achhi hai."),
        ("inflection", "gender_feminine", "-i", "-i", "bachchi", ["bachi", "bacchi"], "pos=noun;gender=fem;number=sg;case=direct", False, "stem_change", "gender_pair: bachcha->bachchi", "Chhoti bachchi hans rahi hai."),
    ]),
    ("kamra", "कमरा", "masc", ["kamraa"], [
        ("inflection", "plural_direct", "-e", "-e", "kamre", [], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Is flat mein teen kamre hain."),
        ("declension", "oblique_plural", "-on", "-on", "kamron", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Sabhi kamron ki cleaning ho gayi."),
    ]),
    ("raasta", "रास्ता", "masc", ["rasta"], [
        ("inflection", "plural_direct", "-e", "-e", "raaste", ["raste"], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Yahan ke raaste kaafi clean hain."),
        ("declension", "oblique_plural", "-on", "-on", "raaston", ["raston"], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Naye raaston par dhyan se chalo."),
    ]),
    ("paisa", "पैसा", "masc", [], [
        ("inflection", "plural_direct", "-e", "-e", "paise", ["paisay"], "pos=noun;gender=masc;number=plural;case=direct", False, "stem_change", "a_ending_masc_pl: a->e", "Thode paise save karna achha hai."),
        ("declension", "oblique_plural", "-on", "-on", "paison", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "stem_change", "a_ending_masc_obl_pl: a->on", "Paison ka hisaab sahi rakho."),
    ]),
    ("dost", "दोस्त", "masc", [], [
        ("inflection", "plural_direct", "zero", "", "dost", [], "pos=noun;gender=masc;number=plural;case=direct", False, "invariant", "consonant_masc_direct_pl_invariant", "Mere sabhi dost shaam ko aayenge."),
        ("declension", "oblique_plural", "-on", "-on", "doston", ["dostoon"], "pos=noun;gender=masc;number=plural;case=oblique", False, "affixal", "consonant_masc_obl_pl: +on", "Doston ke saath dinner plan kiya."),
    ]),
    ("ghar", "घर", "masc", [], [
        ("inflection", "plural_direct", "zero", "", "ghar", [], "pos=noun;gender=masc;number=plural;case=direct", False, "invariant", "consonant_masc_direct_pl_invariant", "Is gali mein kai naye ghar bane hain."),
        ("declension", "oblique_plural", "-on", "-on", "gharon", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "affixal", "consonant_masc_obl_pl: +on", "Sabhi gharon mein light aa gayi."),
    ]),
    ("kaam", "काम", "masc", ["kam"], [
        ("inflection", "plural_direct", "zero", "", "kaam", ["kam"], "pos=noun;gender=masc;number=plural;case=direct", False, "invariant", "consonant_masc_direct_pl_invariant", "Aaj bahut saare kaam pending hain."),
        ("declension", "oblique_plural", "-on", "-on", "kaamon", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "affixal", "consonant_masc_obl_pl: +on", "Zaroori kaamon ko pehle finish karo."),
    ]),
    ("din", "दिन", "masc", [], [
        ("inflection", "plural_direct", "zero", "", "din", [], "pos=noun;gender=masc;number=plural;case=direct", False, "invariant", "consonant_masc_direct_pl_invariant", "Do din baad weekend hai."),
        ("declension", "oblique_plural", "-on", "-on", "dinon", [], "pos=noun;gender=masc;number=plural;case=oblique", False, "affixal", "consonant_masc_obl_pl: +on", "In dinon traffic zyada rehta hai."),
    ]),
    ("kitaab", "किताब", "fem", ["kitab"], [
        ("inflection", "plural_direct", "-ein", "-ein", "kitaabein", ["kitabein", "kitaben", "kitaaben"], "pos=noun;gender=fem;number=plural;case=direct", False, "affixal", "consonant_fem_pl: +ein", "Table par teen kitaabein rakhi hain."),
        ("declension", "oblique_plural", "-on", "-on", "kitaabon", ["kitabon"], "pos=noun;gender=fem;number=plural;case=oblique", False, "affixal", "consonant_fem_obl_pl: +on", "Kitaabon se bahut knowledge milti hai."),
    ]),
    ("baat", "बात", "fem", ["bat"], [
        ("inflection", "plural_direct", "-ein", "-ein", "baatein", ["batein", "baaten", "baten"], "pos=noun;gender=fem;number=plural;case=direct", False, "affixal", "consonant_fem_pl: +ein", "Purani baatein chhodo, kaam par dhyan do."),
        ("declension", "oblique_plural", "-on", "-on", "baaton", ["baton"], "pos=noun;gender=fem;number=plural;case=oblique", False, "affixal", "consonant_fem_obl_pl: +on", "Unki baaton ko dhyan se suno."),
    ]),
    ("raat", "रात", "fem", ["rat"], [
        ("inflection", "plural_direct", "-ein", "-ein", "raatein", ["ratein", "raaten"], "pos=noun;gender=fem;number=plural;case=direct", False, "affixal", "consonant_fem_pl: +ein", "Sardiyon ki raatein lambi hoti hain."),
        ("declension", "oblique_plural", "-on", "-on", "raaton", ["raton"], "pos=noun;gender=fem;number=plural;case=oblique", False, "affixal", "consonant_fem_obl_pl: +on", "Raaton ko der tak jagna theek nahi."),
    ]),
    ("cheez", "चीज़", "fem", ["chiz", "cheej"], [
        ("inflection", "plural_direct", "-ein", "-ein", "cheezein", ["chizein", "cheezen", "chizen"], "pos=noun;gender=fem;number=plural;case=direct", False, "affixal", "consonant_fem_pl: +ein", "Zaroori cheezein bag mein rakh lo."),
        ("declension", "oblique_plural", "-on", "-on", "cheezon", ["chizon"], "pos=noun;gender=fem;number=plural;case=oblique", False, "affixal", "consonant_fem_obl_pl: +on", "Nayi cheezon ko try karna achha hai."),
    ]),
    ("gaadi", "गाड़ी", "fem", ["gadi", "gaadii"], [
        ("inflection", "plural_direct", "-yan", "-iyan", "gaadiyan", ["gadiyan", "gaadiya"], "pos=noun;gender=fem;number=plural;case=direct", False, "stem_change", "i_ending_fem_pl: i->iyan", "Subah road par gaadiyan kam thin."),
        ("declension", "oblique_plural", "-yon", "-iyon", "gaadiyon", ["gadiyon"], "pos=noun;gender=fem;number=plural;case=oblique", False, "stem_change", "i_ending_fem_obl_pl: i->iyon", "Gaadiyon ki speed slow rakho."),
    ]),
    ("kahani", "कहानी", "fem", ["kahaani"], [
        ("inflection", "plural_direct", "-yan", "-iyan", "kahaniyan", ["kahaaniyan", "kahaniya"], "pos=noun;gender=fem;number=plural;case=direct", False, "stem_change", "i_ending_fem_pl: i->iyan", "Bachchon ko nayi kahaniyan pasand hain."),
        ("declension", "oblique_plural", "-yon", "-iyon", "kahaniyon", ["kahaaniyon"], "pos=noun;gender=fem;number=plural;case=oblique", False, "stem_change", "i_ending_fem_obl_pl: i->iyon", "In kahaniyon ka message clear hai."),
    ]),
    ("paani", "पानी", "masc", ["pani"], [
        ("inflection", "plural_direct", "zero", "", "paani", ["pani"], "pos=noun;gender=masc;number=sg;countable=uncountable", False, "invariant", "uncountable_mass_noun_invariant", "Thanda paani peena garmi mein achha lagta hai."),
    ]),
    ("shahar", "शहर", "masc", ["shehar", "sheher"], [
        ("declension", "oblique_plural", "-on", "-on", "shaharon", ["shehron", "shahron"], "pos=noun;gender=masc;number=plural;case=oblique", False, "affixal", "consonant_masc_obl_pl: +on", "Bade shaharon mein metro train chalti hai."),
    ]),
]

# HG_VERB_PARADIGMS: (lemma, native_lemma, root, native_root, lemma_alts, is_irreg_perf, infl_type, forms_dict)
# forms_dict keys: hab_m_sg, hab_f, hab_m_pl, perf_m_sg, perf_f_sg, perf_m_pl, fut_1sg, fut_3sg, fut_pl, imp_fam, imp_pol, conj_part, caus1
# Each value: (inflected, alts, example)
HG_VERB_PARADIGMS = [
    ("karna", "करना", "kar", "कर", ["krna", "karnaa"], True, "irregular", {
        "hab_m_sg": ("karta", ["krta"], "Woh apna kaam roz karta hai."),
        "hab_f": ("karti", ["krti"], "Main voice command par help karti hoon."),
        "hab_m_pl": ("karte", ["krte"], "Hum sab milkar kaam karte hain."),
        "perf_m_sg": ("kiya", ["kyaa", "kia"], "Maine file save kiya aur check kiya."),
        "perf_f_sg": ("ki", ["kii"], "Usne meri kaafi help ki."),
        "perf_m_pl": ("kiye", ["kiyein", "kie"], "Unhone saare steps complete kiye."),
        "fut_1sg": ("karunga", ["kroonga", "karoonga"], "Main kal subah check karunga."),
        "fut_3sg": ("karega", ["krega"], "System thodi der mein update karega."),
        "fut_pl": ("karenge", ["krenge", "karengay"], "Hum sham ko dubara try karenge."),
        "imp_fam": ("karo", ["kro"], "Apna kaam dhyan se karo."),
        "imp_pol": ("kijiye", ["keejiye", "kijie"], "Please thoda wait kijiye."),
        "conj_part": ("karke", ["krke"], "Kaam khatam karke message bhejna."),
        "caus1": ("karana", ["karaana"], "Phone ka backup karana zaroori hai."),
    }),
    ("jaana", "जाना", "ja", "जा", ["jana", "janaa"], True, "suppletive", {
        "hab_m_sg": ("jaata", ["jata"], "Woh subah office jaata hai."),
        "hab_f": ("jaati", ["jati"], "Riya college metro se jaati hai."),
        "hab_m_pl": ("jaate", ["jate"], "Log weekend par bahar jaate hain."),
        "perf_m_sg": ("gaya", ["gya", "gayaa"], "Rahul ghar chala gaya."),
        "perf_f_sg": ("gayi", ["gai", "gyi"], "Train time par nikal gayi."),
        "perf_m_pl": ("gaye", ["gae", "gye"], "Sab dost movie dekhne gaye."),
        "fut_1sg": ("jaunga", ["jaoonga"], "Main shaam ko market jaunga."),
        "fut_3sg": ("jaayega", ["jayega", "jaega"], "Amit kal Delhi jaayega."),
        "fut_pl": ("jaayenge", ["jayenge", "jaenge"], "Hum sab saath jaayenge."),
        "imp_fam": ("jao", ["jaao"], "Seedha andar jao."),
        "imp_pol": ("jaaiye", ["jaiye", "jayiye"], "Please aaram se jaaiye."),
        "conj_part": ("jaakar", ["jakar", "jaake"], "Ghar jaakar call karna."),
    }),
    ("aana", "आना", "aa", "आ", ["ana", "aanaa"], False, "regular", {
        "hab_m_sg": ("aata", ["ata"], "Mujhe Hindi bolna aata hai."),
        "hab_f": ("aati", ["ati"], "Usse English acchi aati hai."),
        "hab_m_pl": ("aate", ["ate"], "Friends ghar par aate rehte hain."),
        "perf_m_sg": ("aaya", ["aya", "aayaa"], "Naya message abhi aaya hai."),
        "perf_f_sg": ("aayi", ["ai", "ayi"], "Subah light waapas aayi."),
        "perf_m_pl": ("aaye", ["aye", "ae"], "Sab log time par aaye."),
        "fut_3sg": ("aayega", ["ayega"], "Update thodi der mein aayega."),
        "fut_pl": ("aayenge", ["ayenge"], "Woh log kal subah aayenge."),
        "imp_fam": ("aao", ["ao"], "Yahan paas aao."),
        "imp_pol": ("aaiye", ["aiye"], "Please andar aaiye."),
    }),
    ("dekhna", "देखना", "dekh", "देख", ["dekhnaa"], False, "regular", {
        "hab_m_sg": ("dekhta", ["dekhtaa"], "Woh roz cricket match dekhta hai."),
        "hab_f": ("dekhti", [], "Maa garden dekhti hai."),
        "hab_m_pl": ("dekhte", [], "Hum weekend par series dekhte hain."),
        "perf_m_sg": ("dekha", ["dekhaa"], "Maine status check karke dekha."),
        "perf_f_sg": ("dekhi", [], "Usne nayi photo dekhi."),
        "perf_m_pl": ("dekhe", [], "Humne kaafi options dekhe."),
        "fut_pl": ("dekhenge", [], "Baad mein result dekhenge."),
        "imp_fam": ("dekho", [], "Screen par notice dekho."),
        "imp_pol": ("dekhiye", ["dekhiyee"], "Please yahan dekhiye."),
        "conj_part": ("dekhkar", ["dekhke"], "Sab dekhkar decide karo."),
        "caus1": ("dikhana", ["dikhaana"], "Mujhe saved list dikhana."),
    }),
    ("sunna", "सुनना", "sun", "सुन", ["sunnaa"], False, "regular", {
        "hab_m_sg": ("sunta", [], "Woh dhyaan se gaana sunta hai."),
        "hab_f": ("sunti", [], "FRIDAY sirf mic on hone par sunti hai."),
        "perf_m_sg": ("suna", ["sunaa"], "Maine yeh news abhi suna hai."),
        "perf_f_sg": ("suni", [], "Unhone poori baat suni."),
        "fut_pl": ("sunenge", [], "Hum audio clip kal sunenge."),
        "imp_fam": ("suno", [], "Meri baat suno."),
        "imp_pol": ("suniye", ["suniyega"], "Please dhyan se suniye."),
        "conj_part": ("sunkar", ["sunke"], "Voice prompt sunkar reply karo."),
    }),
    ("bolna", "बोलना", "bol", "बोल", ["bolnaa"], False, "regular", {
        "hab_m_sg": ("bolta", [], "Woh hamesha clear bolta hai."),
        "hab_f": ("bolti", [], "Woh fast English bolti hai."),
        "hab_m_pl": ("bolte", [], "Hum log Hinglish bolte hain."),
        "perf_m_sg": ("bola", ["bolaa"], "Usne thank you bola."),
        "perf_f_sg": ("boli", [], "Usne sach baat boli."),
        "perf_m_pl": ("bole", [], "Sab ek saath bole."),
        "fut_pl": ("bolenge", [], "Hum baari-baari bolenge."),
        "imp_fam": ("bolo", [], "Thoda dheere bolo."),
        "imp_pol": ("boliye", [], "Please dobara boliye."),
    }),
    ("samajhna", "समझना", "samajh", "समझ", ["samjhna"], False, "regular", {
        "hab_m_sg": ("samajhta", ["samjhta"], "Woh context jaldi samajhta hai."),
        "hab_f": ("samajhti", ["samjhti"], "Main aapki baat samajhti hoon."),
        "hab_m_pl": ("samajhte", ["samjhte"], "Users simple wording samajhte hain."),
        "perf_m_sg": ("samjha", ["samajha"], "Main poora rule samjha."),
        "perf_f_sg": ("samjhi", ["samajhi"], "Ritu ne point turant samjhi."),
        "perf_m_pl": ("samjhe", ["samajhe"], "Sab log plan samjhe."),
        "fut_pl": ("samjhenge", ["samajhenge"], "Hum dheere-dheere sab samjhenge."),
        "imp_fam": ("samjho", [], "Pehle example samjho."),
        "imp_pol": ("samajhiye", ["samjhiye"], "Please situation samajhiye."),
        "caus1": ("samjhana", ["samjhaana"], "Mujhe dobara samjhana."),
    }),
    ("batana", "बताना", "bata", "बता", ["bataana"], False, "regular", {
        "hab_m_sg": ("batata", ["bataata"], "Yeh app sahi time batata hai."),
        "hab_f": ("batati", ["bataati"], "Main aapko step by step batati hoon."),
        "perf_m_sg": ("bataya", ["bataaya", "btya"], "Usne naya update bataya."),
        "perf_f_sg": ("batayi", ["bataayi", "batai"], "Teacher ne trick batayi."),
        "perf_m_pl": ("bataye", ["bataaye"], "Unhone do options bataye."),
        "fut_pl": ("batayenge", ["bataenge"], "Hum baad mein batayenge."),
        "imp_fam": ("batao", ["btao"], "Mujhe sach batao."),
        "imp_pol": ("bataiye", ["bataaiye"], "Please details bataiye."),
    }),
    ("poochhna", "पूछना", "poochh", "पूछ", ["puchna", "poochhnaa"], False, "regular", {
        "hab_m_sg": ("poochhta", ["puchta", "poochta"], "Woh har sawal poochhta hai."),
        "hab_f": ("poochhti", ["puchti", "poochti"], "Unclear hone par woh poochhti hai."),
        "perf_m_sg": ("poochha", ["pucha", "poocha"], "Maine usse time poochha."),
        "perf_f_sg": ("poochhi", ["puchi", "poochi"], "Usne ek zaroori baat poochhi."),
        "imp_fam": ("poochho", ["pucho", "poocho"], "Jo doubt ho woh poochho."),
        "imp_pol": ("poochhiye", ["puchiye"], "Please phir se poochhiye."),
    }),
    ("padhna", "पढ़ना", "padh", "पढ़", ["parhna", "padna"], False, "regular", {
        "hab_m_sg": ("padhta", ["parhta"], "Woh roz news padhta hai."),
        "hab_f": ("padhti", ["parhti"], "Woh night mein notes padhti hai."),
        "perf_m_sg": ("padha", ["parha"], "Maine tera message abhi padha."),
        "perf_f_sg": ("padhi", ["parhi"], "Usne poori book padhi."),
        "perf_m_pl": ("padhe", ["parhe"], "Humne saare chapters padhe."),
        "fut_pl": ("padhenge", ["parhenge"], "Kal naya topic padhenge."),
        "imp_fam": ("padho", ["parho"], "Dhyan se padho."),
    }),
    ("likhna", "लिखना", "likh", "लिख", ["likhnaa"], False, "regular", {
        "hab_m_sg": ("likhta", [], "Woh clean code likhta hai."),
        "hab_f": ("likhti", [], "Woh diary mein notes likhti hai."),
        "perf_m_sg": ("likha", [], "Maine short summary likha."),
        "perf_f_sg": ("likhi", [], "Usne email likhi."),
        "perf_m_pl": ("likhe", [], "Humne tests likhe."),
        "imp_fam": ("likho", [], "Point wise likho."),
        "imp_pol": ("likhiye", [], "Please apna naam likhiye."),
    }),
    ("seekhna", "सीखना", "seekh", "सीख", ["sikhna"], False, "regular", {
        "hab_m_sg": ("seekhta", ["sikhta"], "Woh har din kuch naya seekhta hai."),
        "hab_f": ("seekhti", ["sikhti"], "Woh Hindi typing seekhti hai."),
        "perf_m_sg": ("seekha", ["sikha"], "Maine aaj bahut kuch seekha."),
        "fut_pl": ("seekhenge", ["sikhenge"], "Hum practice se jaldi seekhenge."),
        "caus1": ("sikhaana", ["sikhana"], "Kisi ko sikhaana achhi baat hai."),
    }),
    ("dena", "देना", "de", "दे", ["denaa"], True, "irregular", {
        "hab_m_sg": ("deta", [], "Woh hamesha sahi advice deta hai."),
        "hab_f": ("deti", [], "App instant feedback deti hai."),
        "perf_m_sg": ("diya", ["dya"], "Maine answer de diya."),
        "perf_f_sg": ("di", ["dii"], "Usne permission de di."),
        "perf_m_pl": ("diye", ["die"], "System ne teen alerts diye."),
        "fut_3sg": ("dega", [], "Phone reminder bhej dega."),
        "fut_pl": ("denge", [], "Hum kal feedback denge."),
        "imp_fam": ("do", [], "Mujhe thoda time do."),
        "imp_pol": ("dijiye", ["deejiye"], "Please sahi jankari dijiye."),
    }),
    ("lena", "लेना", "le", "ले", ["lenaa"], True, "irregular", {
        "hab_m_sg": ("leta", [], "Woh har step sochkar leta hai."),
        "hab_f": ("leti", [], "Subah woh chai leti hai."),
        "perf_m_sg": ("liya", ["lya"], "Maine naya phone le liya."),
        "perf_f_sg": ("li", ["lii"], "Usne screenshot le li."),
        "perf_m_pl": ("liye", ["lie"], "Humne fresh fruits liye."),
        "fut_pl": ("lenge", [], "Hum shaam ko decision lenge."),
        "imp_fam": ("lo", [], "Apna bag le lo."),
        "imp_pol": ("lijiye", ["leejiye"], "Please yeh copy lijiye."),
    }),
    ("hona", "होना", "ho", "हो", ["honaa"], True, "irregular", {
        "hab_m_sg": ("hota", [], "Offline mode mein sab fast hota hai."),
        "hab_f": ("hoti", [], "Check se mistake kam hoti hai."),
        "hab_m_pl": ("hote", [], "Rules sabke liye same hote hain."),
        "perf_m_sg": ("hua", ["huaa"], "Sab kaam time par hua."),
        "perf_f_sg": ("hui", ["huii"], "Meeting abhi start hui."),
        "perf_m_pl": ("hue", [], "Saare tests pass hue."),
        "fut_3sg": ("hoga", [], "Kal mausam saaf hoga."),
        "fut_pl": ("honge", [], "Sab log shaam tak ready honge."),
    }),
    ("khaana", "खाना", "kha", "खा", ["khana"], False, "regular", {
        "hab_m_sg": ("khaata", ["khata"], "Woh roz fruit khaata hai."),
        "hab_f": ("khaati", ["khati"], "Woh simple khana khaati hai."),
        "perf_m_sg": ("khaaya", ["khaya"], "Maine lunch abhi khaaya."),
        "perf_f_sg": ("khaayi", ["khayi", "khai"], "Usne garam roti khaayi."),
        "imp_fam": ("khao", ["khaao"], "Time par khana khao."),
    }),
    ("peena", "पीना", "pee", "पी", ["pina", "peenaa"], True, "irregular", {
        "hab_m_sg": ("peeta", ["pita"], "Woh subah green tea peeta hai."),
        "perf_m_sg": ("piya", ["piyaa"], "Maine ek glass paani piya."),
        "perf_f_sg": ("pi", ["pii"], "Usne thandi lassi pi."),
        "imp_pol": ("pijiye", ["peejiye"], "Please thoda paani pijiye."),
    }),
    ("rakhna", "रखना", "rakh", "रख", ["rakhnaa"], False, "regular", {
        "hab_m_sg": ("rakhta", [], "Woh har file folder mein rakhta hai."),
        "hab_f": ("rakhti", [], "App data offline rakhti hai."),
        "perf_m_sg": ("rakha", [], "Maine phone table par rakha."),
        "perf_f_sg": ("rakhi", [], "Usne chaabi pocket mein rakhi."),
        "imp_pol": ("rakhiye", [], "Please bharosa rakhiye."),
    }),
    ("chalna", "चलना", "chal", "चल", ["chalnaa"], False, "regular", {
        "hab_m_sg": ("chalta", [], "App bina net ke chalta hai."),
        "hab_f": ("chalti", [], "Bahar thandi hawa chalti hai."),
        "perf_m_sg": ("chala", [], "Program bina error chala."),
        "perf_f_sg": ("chali", [], "Subah pehli bus chali."),
        "imp_fam": ("chalo", [], "Chalo ab kaam shuru karein."),
        "caus1": ("chalaana", ["chalana"], "Music player chalaana aasaan hai."),
    }),
    ("rukna", "रुकना", "ruk", "रुक", [], False, "regular", {
        "hab_m_sg": ("rukta", [], "Woh red light par rukta hai."),
        "perf_m_sg": ("ruka", [], "Shoor turant ruka."),
        "perf_f_sg": ("ruki", [], "Baarish thodi der baad ruki."),
        "imp_fam": ("ruko", [], "Ek second ruko."),
        "imp_pol": ("rukiye", [], "Please thoda rukiye."),
    }),
    ("sochna", "सोचना", "soch", "सोच", [], False, "regular", {
        "hab_m_sg": ("sochta", [], "Woh har step pehle sochta hai."),
        "perf_m_sg": ("socha", [], "Maine ek naya idea socha."),
        "perf_f_sg": ("sochi", [], "Usne ek acchi baat sochi."),
        "conj_part": ("sochkar", ["sochke"], "Sochkar reply bhejna."),
    }),
    ("milna", "मिलना", "mil", "मिल", [], False, "regular", {
        "hab_m_sg": ("milta", [], "Yahan saaf paani milta hai."),
        "hab_f": ("milti", [], "Mehnat se safalta milti hai."),
        "perf_m_sg": ("mila", [], "Mujhe sahi answer mila."),
        "perf_f_sg": ("mili", [], "File backup mein mili."),
        "perf_m_pl": ("mile", [], "Purane dost kal mile."),
        "fut_pl": ("milenge", [], "Hum Monday ko milenge."),
    }),
    ("kholna", "खोलना", "khol", "खोल", [], False, "regular", {
        "hab_m_sg": ("kholta", [], "Woh subah shop kholta hai."),
        "perf_m_sg": ("khola", [], "Maine settings page khola."),
        "perf_f_sg": ("kholi", [], "Usne window kholi."),
        "imp_fam": ("kholo", [], "Browser tab kholo."),
        "imp_pol": ("kholiye", [], "Please door kholiye."),
    }),
]

# HG_ADJECTIVES: (lemma, native_lemma, lemma_alts, fem, fem_alts, masc_pl_obl, pl_alts, abstract_noun, ab_alts, example)
HG_ADJECTIVES = [
    ("achha", "अच्छा", ["accha", "acha", "achhaa"], "achhi", ["acchi", "achi"], "achhe", ["acche", "ache"], "achhai", ["acchai"], "Yeh achha idea hai; achhi baat hai; achhe log madad karte hain."),
    ("bura", "बुरा", ["buraa"], "buri", ["burii"], "bure", [], "burai", ["buraai"], "Bura waqt nikal jaata hai; buri aadat chhod do."),
    ("bada", "बड़ा", ["badaa"], "badi", ["badii"], "bade", [], "", [], "Bada screen comfortable hai; badi file compress karo; bade log samajhte hain."),
    ("chhota", "छोटा", ["chota"], "chhoti", ["choti"], "chhote", ["chote"], "", [], "Chhota cache tez hai; chhoti galti sudhar lo; chhote steps lo."),
    ("naya", "नया", ["nayaa"], "nayi", ["nai", "nayii"], "naye", ["nae"], "", [], "Naya version ready hai; nayi list dekho; naye words add karo."),
    ("purana", "पुराना", ["puraana"], "purani", ["puraani"], "purane", ["puraane"], "", [], "Purana backup safe hai; purani settings rehne do."),
    ("theek", "ठीक", ["thik", "theekh"], "", [], "", [], "", [], "Sab bilkul theek chal raha hai."),
    ("aasaan", "आसान", ["asan", "asaan"], "", [], "", [], "aasani", ["asani"], "Yeh tareeka kaafi aasaan hai; practice se aasani hoti hai."),
]

# HG_PRONOUNS: (lemma, native, alts, inflected, inf_alts, morph_cat, features, rule, example)
HG_PRONOUNS = [
    ("main", "मैं", ["mein", "mai"], "mujhe", ["mjhe", "mujhko"], "dative_accusative", "pos=pronoun;person=1;number=sg;case=dative", "pronoun_obl: main->mujhe", "Mujhe water chahiye."),
    ("main", "मैं", ["mein", "mai"], "mera", ["meraa"], "possessive_masc", "pos=pronoun;person=1;number=sg;case=genitive;gender=masc", "pronoun_gen: main->mera", "Mera phone offline kaam karta hai."),
    ("main", "मैं", ["mein", "mai"], "meri", ["merii"], "possessive_fem", "pos=pronoun;person=1;number=sg;case=genitive;gender=fem", "pronoun_gen: main->meri", "Meri file save ho gayi."),
    ("tum", "तुम", ["tm"], "tumhe", ["tumhein", "tumko"], "dative_accusative", "pos=pronoun;person=2;honorific=familiar;case=dative", "pronoun_obl: tum->tumhe", "Tumhe yeh feature pasand aayega."),
    ("tum", "तुम", ["tm"], "tumhara", ["tmhara", "tumhaara"], "possessive_masc", "pos=pronoun;person=2;honorific=familiar;case=genitive", "pronoun_gen: tum->tumhara", "Tumhara naam kya hai?"),
    ("aap", "आप", ["ap"], "aapko", ["apko"], "dative_accusative", "pos=pronoun;person=2;honorific=polite;case=dative", "pronoun_obl: aap->aapko", "Aapko kaunsi setting change karni hai?"),
    ("aap", "आप", ["ap"], "aapka", ["apka", "aapkaa"], "possessive_masc", "pos=pronoun;person=2;honorific=polite;case=genitive;gender=masc", "pronoun_gen: aap->aapka", "Aapka din shubh ho."),
    ("aap", "आप", ["ap"], "aapki", ["apki", "aapkii"], "possessive_fem", "pos=pronoun;person=2;honorific=polite;case=genitive;gender=fem", "pronoun_gen: aap->aapki", "Main aapki madad ke liye ready hoon."),
    ("yah", "यह", ["yeh", "ye"], "ise", ["isse"], "oblique_sg", "pos=pronoun;demonstrative=proximal;number=sg;case=oblique", "pronoun_obl: yah->ise", "Ise local storage mein save karo."),
    ("wah", "वह", ["woh", "wo"], "use", ["usse"], "oblique_sg", "pos=pronoun;demonstrative=distal;number=sg;case=oblique", "pronoun_obl: wah->use", "Use sahi message bhej diya."),
]

# HG_AFFIXES: (morph_type, morpheme, prefix_or_suffix, lemma, root, inflected, alts, pos_in, pos_out, features, deriv_info, rule, example)
HG_AFFIXES = [
    ("prefix", "na-", "na-", "samajh", "samajh", "nasamajh", ["naasamajh"], "noun", "adjective", "polarity=negation", "na+stem", "na+samajh", "Nasamajh faisla mat lo."),
    ("prefix", "na-", "na-", "pasand", "pasand", "napasand", ["naapasand"], "noun", "adjective", "polarity=negation", "na+noun", "na+pasand", "Mujhe shor bilkul napasand hai."),
    ("prefix", "be-", "be-", "kaar", "kaar", "bekar", ["bekaar"], "noun", "adjective", "polarity=privative", "be+noun", "be+kaar", "Bekar files delete kar do."),
    ("prefix", "be-", "be-", "shak", "shak", "beshak", [], "noun", "adverb", "modality=certainty", "be+noun", "be+shak", "Beshak aap try kar sakte hain."),
    ("prefix", "un-", "un-", "padh", "padh", "anpadh", [], "verb", "adjective", "polarity=negation", "an+verb", "an+padh", "Padhai har insaan ko aage badhati hai."),
    ("suffix", "-daar", "-daar", "samajh", "samajh", "samajhdaar", ["samajhdar"], "noun", "adjective", "quality=possessing", "noun->adj", "noun+daar", "Woh kaafi samajhdaar user hai."),
    ("suffix", "-daar", "-daar", "imaan", "imaan", "imaandaar", ["imandaar", "imandar"], "noun", "adjective", "quality=possessing", "noun->adj", "noun+daar", "Imaandaar log bharosemand hote hain."),
    ("suffix", "-pan", "-pan", "bachcha", "bach", "bachpan", ["bachpann"], "noun", "noun", "state=abstract_noun", "noun->abstract_noun", "bach+pan", "Bachpan ki yaadein special hoti hain."),
    ("suffix", "-ta", "-ta", "mitr", "mitr", "mitrata", ["mitrta"], "noun", "noun", "state=abstract_noun", "noun->abstract_noun", "mitr+ta", "Sachi mitrata mushkil waqt mein dikhti hai."),
    ("suffix", "-i", "-i", "dost", "dost", "dosti", ["dostii"], "noun", "noun", "state=relationship", "noun->abstract_noun", "dost+i", "Unki dosti bahut purani hai."),
    ("suffix", "-wala", "-wala", "kaam", "kaam", "kaamwala", ["kaamwaala"], "noun", "noun", "agent=associated", "noun->agent_noun", "noun+wala", "Zaroori kaamwala message pin karo."),
    ("suffix", "-wala", "-wala", "chai", "chai", "chaiwala", ["chaiwaala"], "noun", "noun", "agent=occupation", "noun->agent_noun", "noun+wala", "Subah nukkad par chaiwala milta hai."),
]

# HG_CODE_SWITCHED_VERBS: (en_verb, hg_verb_list)
# Forms generated: base (word_formation), kiya (past_perf), karega (future_3sg), karunga (future_1sg), karo (imp_fam)
HG_CODE_SWITCHED_VERBS = [
    ("save", "Use 'note ko save karna' safely offline.", "File ko save kiya.", "App automatic save karega.", "Apni setting save karo."),
    ("download", "Wait karke file download karna.", "Usne update download kiya.", "Browser file download karega.", "Naya pack download karo."),
    ("update", "Weekly schedule mein status update karna.", "Maine record update kiya.", "System index update karega.", "Settings update karo."),
    ("check", "Save karne se pehle check karna.", "Maine integrity check kiya.", "Validator data check karega.", "CRC hash check karo."),
    ("search", "Local index mein word search karna.", "Usne synonym search kiya.", "Engine lookup search karega.", "Apna word search karo."),
    ("open", "Settings panel open karna.", "Usne document open kiya.", "Button dialog open karega.", "Menu open karo."),
    ("delete", "Sirf duplicate records delete karna.", "Maine temp file delete kiya.", "Cleanup tool logs delete karega.", "Purana draft delete karo."),
    ("send", "Confirmation ke baad message send karna.", "Usne report send kiya.", "App alert send karega.", "Reply send karo."),
    ("call", "Shaam ko mujhe call karna.", "Usne office se call kiya.", "Woh 5 baje call karega.", "Abhi call karo."),
    ("share", "Notes doston ke saath share karna.", "Usne link share kiya.", "Woh summary share karega.", "Apna feedback share karo."),
    ("start", "Voice session start karna.", "System ne pipeline start kiya.", "Service background mein start karega.", "Abhi test start karo."),
    ("stop", "Playback turant stop karna.", "User ne audio stop kiya.", "Timer alarm stop karega.", "Recording stop karo."),
    ("copy", "Backup directory mein copy karna.", "Usne folder copy kiya.", "Script files copy karega.", "Text copy karo."),
    ("edit", "Source file safely edit karna.", "Maine config edit kiya.", "Admin entry edit karega.", "Draft edit karo."),
    ("install", "Verify karke APK install karna.", "Team ne build install kiya.", "Installer package install karega.", "App install karo."),
]

# HG_CODE_SWITCHED_PLURALS: (en_noun, plural_en, context_example)
HG_CODE_SWITCHED_PLURALS = [
    ("file", "files", "Saari files local folder mein hain."),
    ("folder", "folders", "Naye folders backup ke liye banaye."),
    ("setting", "settings", "Apni settings check kar lo."),
    ("message", "messages", "Saare messages offline saved hain."),
    ("update", "updates", "Naye updates verify ho gaye."),
    ("note", "notes", "Important notes yahan likhe hain."),
    ("photo", "photos", "Purani photos album mein hain."),
    ("video", "videos", "Offline videos smoothly chalte hain."),
    ("number", "numbers", "Dono numbers match kar rahe hain."),
    ("friend", "friends", "Mere saare friends weekend par milenge."),
]
