/*
 * text.c - text normaliser and letter-to-sound front end (British English).
 *
 * One word becomes phonemes like this:
 *   every letter emits a chunk of 0-2 phonemes chosen by that letter's
 *   classification tree from the four letters on each side
 *   (src/text_rules.h; Black, Lenzo & Pagel 1998);
 *   -> an exception entry, found by hash, patches the letters the trees
 *      get wrong; function words carry a second, weak form;
 *   -> else a word with no vowel letter is spelt out;
 *   -> else a regular suffix on a dictionary stem keeps the stem's own
 *      pronunciation;
 *   -> the word gets exactly one primary stress.
 *
 * The text level handles ASCII plus the pound sign: letters, apostrophes
 * inside words, numbers (cardinals with the British "and", ordinals,
 * years, decimals, money, times, day-month dates, per cent), a few
 * abbreviations, and punctuation for phrasing.  Any other byte separates
 * words.
 */
#include "text.h"
#include "text_rules.h"
#include "phonemes.h"
#include "dsp.h"

#define MAX_WORD    31                   /* letters per word; longer words are cut here */
#define MAX_WPH     (2 * MAX_WORD + 2)   /* every letter emits at most two phonemes */

/* ---- letters and word lists ------------------------------------------- */

static int is_letter(char c)
{
    return c >= 'a' && c <= 'z';
}

static int is_vowel_l(char c)
{
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y';
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int is_upper(char c)
{
    return c >= 'A' && c <= 'Z';
}

static char lower(char c)
{
    return is_upper(c) ? (char)(c + ('a' - 'A')) : c;
}

static unsigned str_len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

/* A word list is a run of NUL-terminated strings ended by an empty one.
 * Returns the index of w in the list, or -1. */
static int list_find(const char *list, const char *w, unsigned len)
{
    int idx = 0;
    while (*list) {
        unsigned l = str_len(list), i = 0;
        if (l == len)
            while (i < len && list[i] == w[i])
                i++;
        if (l == len && i == len)
            return idx;
        list += l + 1;
        idx++;
    }
    return -1;
}

static const char *list_get(const char *list, unsigned idx)
{
    while (idx--)
        list += str_len(list) + 1;
    return list;
}

/* ---- letter trees ------------------------------------------------------ */

static unsigned letter_value(char c)
{
    return c == '\'' ? G2P_V_APOS : (unsigned)(c - 'a') + 1u;
}

/* The context positions a question can ask about, relative to the letter
 * being converted (text_rules.h: three bits select one of these). */
static const int8_t q_offsets[8] = { -4, -3, -2, -1, 1, 2, 3, 4 };

static unsigned take(unsigned *at, unsigned n)
{
    return take_bits(g2p_bits, at, n);
}

/* The next symbol of a canonical Huffman code with lengths[i] codes of i + 1 bits. */
static unsigned symbol(unsigned *at, const uint8_t *lengths)
{
    unsigned code = 0, first = 0, before = 0;
    for (;; lengths++) {
        code = code << 1 | take(at, 1);
        first <<= 1;
        if (code - first < *lengths)
            return before + code - first;
        before += *lengths;
        first += *lengths;
    }
}

static unsigned tree_code(const char *w, unsigned len, unsigned i)
{
    unsigned at = G2P_TREES + g2p_tree_index[letter_value(w[i]) - 1u];
    while (take(&at, 1)) {
        unsigned q = take(&at, 8), v = G2P_Q_VALUE(q), c, open;
        int pos = (int)i + q_offsets[G2P_Q_OFFSET(q)], yes;
        c = (pos < 0 || pos >= (int)len) ? 0u : letter_value(w[pos]);
        if (v < G2P_V_VOWEL) {
            yes = (c == v);
        } else {
            char ch = (c >= 1u && c <= 26u) ? (char)('a' + c - 1u) : 0;
            int vowel = ch && is_vowel_l(ch);
            yes = v == G2P_V_VOWEL ? vowel
                : v == G2P_V_CONS ? (ch && !vowel)
                : v == G2P_V_FRONT ? (ch == 'e' || ch == 'i' || ch == 'y')
                : (ch == 'a' || ch == 'o' || ch == 'u');
        }
        /* past the tree for yes: each question opens two trees and closes one */
        for (open = yes ? 0 : 1; open;) {
            if (take(&at, 1)) {
                take(&at, 8);
                open++;
            } else {
                symbol(&at, g2p_code_lengths);
                open--;
            }
        }
    }
    return symbol(&at, g2p_code_lengths);
}

static void tree_codes(const char *w, unsigned len, uint8_t *codes)
{
    unsigned i;
    for (i = 0; i < len; i++)
        codes[i] = (uint8_t)tree_code(w, len, i);
}

/* ---- exceptions -------------------------------------------------------- */

/* FNV-1a (Fowler, Noll, Vo): 32-bit offset basis and prime. */
#define FNV_BASIS 2166136261u
#define FNV_PRIME 16777619u

/* marker: 0, or a character appended to the word to reach the entry for a
 * homograph's context form (data/homographs.txt, classes '1'..'3'). */
static uint32_t word_hash(const char *w, unsigned len, char marker)
{
    uint32_t h = FNV_BASIS ^ G2P_HASH_SEED;
    unsigned i;
    for (i = 0; i < len; i++)
        h = (h ^ (uint8_t)w[i]) * FNV_PRIME;
    if (marker)
        h = (h ^ (uint8_t)marker) * FNV_PRIME;
    return h;
}

/* Reads the patch list at bit *at, leaving *at after it, and puts its chunks
 * into the first len codes (0: only passes over it). */
static void apply_patches(unsigned *at, uint8_t *codes, unsigned len)
{
    do {
        unsigned pos = g2p_position[symbol(at, g2p_position_lengths)], code = symbol(at, g2p_code_lengths);
        if (pos < len)
            codes[pos] = (uint8_t)code;
    } while (take(at, 1));
}

/* Returns the bit where the entry's function-word bit is, or 0 if the word has no entry. */
static unsigned find_exception(const char *w, unsigned len, char marker)
{
    uint32_t want = word_hash(w, len, marker) >> (32u - G2P_HASH_BITS);
    unsigned part = (unsigned)(want >> (G2P_HASH_BITS - G2P_INDEX_BITS));
    uint32_t h = (uint32_t)part << (G2P_HASH_BITS - G2P_INDEX_BITS);
    unsigned at = g2p_exc_index[part], end = g2p_exc_index[part + 1u];
    while (at < end) {
        unsigned lists;
        while (take(&at, 1))
            h += 1u << G2P_RICE_BITS;
        h += take(&at, G2P_RICE_BITS);
        if (h == want)
            return at;
        for (lists = 1u + take(&at, 1); lists; lists--)
            apply_patches(&at, 0, 0);
    }
    return 0;
}

/* ---- codes to phonemes, stress ----------------------------------------- */

static int is_vowel_ph(unsigned ph)
{
    return ph < PH_COUNT && (ph_info[ph].cls & PC_VOWEL);
}

static unsigned expand(const uint8_t *codes, unsigned len, uint8_t *ph, uint8_t *st, unsigned max)
{
    unsigned i, k, n = 0;
    for (i = 0; i < len; i++)
        for (k = 0; k < 2; k++) {
            unsigned b = g2p_codes[2u * codes[i] + k];
            if (b && n < max) {
                ph[n] = (uint8_t)G2P_PH(b);
                st[n] = (uint8_t)G2P_STRESS(b);
                n++;
            }
        }
    return n;
}

/* Exactly one primary stress (stress digits: 1 primary, 2 secondary): the
 * last primary the trees gave, else the last secondary, else the first
 * vowel that is not schwa, else the first vowel.  The
 * last, because where the trees give two the main stress is the later one
 * ("automation"). */
static void fix_stress(const uint8_t *ph, uint8_t *st, unsigned n)
{
    unsigned i, pick = n, rank = 0;
    for (i = 0; i < n; i++) {
        unsigned r;
        if (!is_vowel_ph(ph[i]))
            continue;
        r = st[i] == 1 ? 4u : st[i] == 2 ? 3u : ph[i] != PH_AX ? 2u : 1u;
        if (r > rank || (r == rank && r >= 3u)) {
            rank = r;
            pick = i;
        }
    }
    for (i = 0; i < n; i++)
        if (is_vowel_ph(ph[i])) {
            if (i == pick)
                st[i] = 1;
            else if (st[i] == 1)
                st[i] = 2;
        }
}

/* ---- regular suffixes on dictionary stems ------------------------------- */

#define STEM_PLAIN   1u   /* walk-ed */
#define STEM_ADD_E   2u   /* mak-ing -> make */
#define STEM_UNDOUBLE 4u  /* stopp-ed -> stop */
#define STEM_Y       8u   /* tr-ies -> try */
#define MIN_STEM     3u

/* Chosen by measurement on Britfone:
 * each of these fixes more words than it breaks.  First match wins. */
static const struct { const char *suf; uint8_t ends; uint8_t verb; } suffixes[] = {
    { "ies", STEM_Y, 0 }, { "ied", STEM_Y, 0 },
    { "ing", STEM_PLAIN | STEM_ADD_E | STEM_UNDOUBLE, 1 },
    { "ed", STEM_PLAIN | STEM_ADD_E | STEM_UNDOUBLE, 1 },
    { "es", STEM_PLAIN, 0 }, { "est", STEM_PLAIN | STEM_ADD_E | STEM_UNDOUBLE, 0 },
    { "ly", STEM_PLAIN, 0 }, { "ness", STEM_PLAIN, 0 }, { "ment", STEM_PLAIN, 0 },
    { "ments", STEM_PLAIN, 0 }, { "'s", STEM_PLAIN, 0 }, { "s", STEM_PLAIN, 0 },
};

/* If cand is a dictionary word (not a function word), writes its codes
 * as a word on its own and returns 1.  verb: prefer a homograph's verb
 * form, because the stem of an -ed or -ing form is a verb. */
static int stem_codes(const char *cand, unsigned len, int verb, uint8_t *codes)
{
    unsigned p = verb ? find_exception(cand, len, '1') : 0;
    if (!p)
        p = find_exception(cand, len, 0);
    if (!p || take(&p, 1))
        return 0;
    tree_codes(cand, len, codes);
    apply_patches(&p, codes, len);
    return 1;
}

static void try_suffixes(const char *word, unsigned len, uint8_t *codes)
{
    unsigned r;
    for (r = 0; r < sizeof suffixes / sizeof suffixes[0]; r++) {
        const char *suf = suffixes[r].suf;
        unsigned sl = str_len(suf), slen, i, e;
        char cand[MAX_WORD + 2];
        uint8_t sc[MAX_WORD + 2];
        if (len < sl + MIN_STEM)
            continue;
        for (i = 0; i < sl && word[len - sl + i] == suf[i]; i++)
            ;
        if (i < sl)
            continue;
        slen = len - sl;
        for (i = 0; i < slen; i++)
            cand[i] = word[i];
        for (e = STEM_PLAIN; e <= STEM_Y; e <<= 1) {
            unsigned clen = slen, keep = slen, doubled = 0;
            if (!(suffixes[r].ends & e))
                continue;
            if (e == STEM_ADD_E) {
                cand[clen++] = 'e';
            } else if (e == STEM_UNDOUBLE) {
                if (slen < MIN_STEM + 1u || word[slen - 1] != word[slen - 2] || is_vowel_l(word[slen - 1]))
                    continue;
                clen = keep = slen - 1u;
                doubled = 1;
            } else if (e == STEM_Y) {
                cand[clen++] = 'y';
                keep = clen;         /* the y's phoneme sits on the suffix's i */
            }
            if (stem_codes(cand, clen, suffixes[r].verb, sc)) {
                for (i = 0; i < keep; i++)
                    codes[i] = sc[i];
                if (doubled)
                    codes[keep] = G2P_CODE_NONE;
                return;
            }
        }
    }
}

/* ---- spelling ---------------------------------------------------------- */

/* British letter names (Britfone's entries for the letters; "zed",
 * "aitch").  Each entry is a run of chunk-format bytes ended by 0xff. */
#define LN(ph, s) ((uint8_t)(((s) << 6) | (ph)))
static const uint8_t letter_names[] = {
    /* a */ LN(PH_EY, 1), 0xff,
    /* b */ LN(PH_B, 0), LN(PH_IY, 1), 0xff,
    /* c */ LN(PH_S, 0), LN(PH_IY, 1), 0xff,
    /* d */ LN(PH_D, 0), LN(PH_IY, 1), 0xff,
    /* e */ LN(PH_IY, 1), 0xff,
    /* f */ LN(PH_EH, 1), LN(PH_F, 0), 0xff,
    /* g */ LN(PH_JH, 0), LN(PH_IY, 1), 0xff,
    /* h */ LN(PH_EY, 1), LN(PH_CH, 0), 0xff,
    /* i */ LN(PH_AY, 1), 0xff,
    /* j */ LN(PH_JH, 0), LN(PH_EY, 1), 0xff,
    /* k */ LN(PH_K, 0), LN(PH_EY, 1), 0xff,
    /* l */ LN(PH_EH, 1), LN(PH_L, 0), 0xff,
    /* m */ LN(PH_EH, 1), LN(PH_M, 0), 0xff,
    /* n */ LN(PH_EH, 1), LN(PH_N, 0), 0xff,
    /* o */ LN(PH_OW, 1), 0xff,
    /* p */ LN(PH_P, 0), LN(PH_IY, 1), 0xff,
    /* q */ LN(PH_K, 0), LN(PH_Y, 0), LN(PH_UW, 1), 0xff,
    /* r */ LN(PH_AA, 1), 0xff,
    /* s */ LN(PH_EH, 1), LN(PH_S, 0), 0xff,
    /* t */ LN(PH_T, 0), LN(PH_IY, 1), 0xff,
    /* u */ LN(PH_Y, 0), LN(PH_UW, 1), 0xff,
    /* v */ LN(PH_V, 0), LN(PH_IY, 1), 0xff,
    /* w */ LN(PH_D, 0), LN(PH_AH, 1), LN(PH_B, 0), LN(PH_AX, 0), LN(PH_L, 0), LN(PH_Y, 0), LN(PH_UW, 0), 0xff,
    /* x */ LN(PH_EH, 1), LN(PH_K, 0), LN(PH_S, 0), 0xff,
    /* y */ LN(PH_W, 0), LN(PH_AY, 1), 0xff,
    /* z */ LN(PH_Z, 0), LN(PH_EH, 1), LN(PH_D, 0), 0xff,
};

static unsigned spell(const char *word, unsigned len, uint8_t *ph, uint8_t *st, unsigned max)
{
    unsigned i, n = 0;
    for (i = 0; i < len; i++) {
        const uint8_t *p = letter_names;
        unsigned k;
        if (!is_letter(word[i]))
            continue;
        for (k = 0; k < (unsigned)(word[i] - 'a'); k++)
            while (*p++ != 0xff)
                ;
        while (*p != 0xff && n < max) {
            ph[n] = (uint8_t)G2P_PH(*p);
            st[n] = (uint8_t)G2P_STRESS(*p);
            n++;
            p++;
        }
    }
    return n;
}

static int needs_spelling(const char *word, unsigned len)
{
    unsigned i;
    if (len == 1)
        return 1;
    for (i = 0; i < len; i++)
        if (is_vowel_l(word[i]))
            return 0;
    return 1;
}

/* ---- one word ----------------------------------------------------------- */

#define W_WEAK   1u   /* use a function word's weak form */
#define W_SPELL  2u   /* say the letters' names */

/* word: lowercase letters and apostrophes.  cue: 0 or the homograph class
 * ('1'..'3') suggested by the word before.  *func is set for a function
 * word.  With W_WEAK a function word comes back in its weak form. */
static unsigned word_to_phones(const char *word, unsigned len, uint8_t *ph, uint8_t *st, unsigned max,
                               int *func, unsigned how, char cue)
{
    uint8_t codes[MAX_WORD + 2];
    unsigned n, e;
    *func = 0;
    if (len == 0)
        return 0;
    if (len > MAX_WORD)
        len = MAX_WORD;
    if (how & W_SPELL)
        return spell(word, len, ph, st, max);
    tree_codes(word, len, codes);
    e = cue ? find_exception(word, len, cue) : 0;
    if (!e)
        e = find_exception(word, len, 0);
    if (e) {
        if (take(&e, 1)) {
            *func = 1;
            if (how & W_WEAK) {
                unsigned i;
                /* a weak form's vowels are unstressed in the table; a word
                 * with no weak form of its own keeps its vowels and its
                 * main stress becomes secondary */
                apply_patches(&e, codes, 0);
                apply_patches(&e, codes, len);
                n = expand(codes, len, ph, st, max);
                for (i = 0; i < n; i++)
                    if (st[i] == 1)
                        st[i] = 2;
                return n;
            }
        }
        apply_patches(&e, codes, len);
    } else if (needs_spelling(word, len)) {
        return spell(word, len, ph, st, max);
    } else {
        try_suffixes(word, len, codes);
    }
    n = expand(codes, len, ph, st, max);
    fix_stress(ph, st, n);
    return n;
}

unsigned text_word_to_phones(const char *word, unsigned len, uint8_t *ph, uint8_t *stress, unsigned max)
{
    int func;
    return word_to_phones(word, len, ph, stress, max, &func, 0, 0);
}

/* ---- speaking words into the phrase buffer ------------------------------ */

#define GIVEN_RING 8u          /* content words remembered for de-accenting */
/* A phrase with no punctuation is broken before a conjunction once it holds
 * this many phonemes (about two seconds of speech at ~80 ms a phoneme). */
#define BREAK_MIN_PHONES 28u

typedef struct {
    holly_t *t;
    holly_pcm_cb cb;
    void *user;
    unsigned frames;
    int emphasis_allowed;   /* text has lowercase letters: all-caps words are emphasised */
    unsigned phrase_words;  /* words since the last sentence or comma break */
    int wh_question;        /* phrase started with a wh-word */
    /* previous word: homograph cue, linking r, strong form at a phrase end */
    char last_word[MAX_WORD];
    unsigned last_len, last_start;
    int last_weak, last_link_r, last_month;
    unsigned last_close;    /* previous word is a weak "the" (PH_IY) or "to" (PH_UH): the vowel it takes before a vowel */
    uint16_t given[GIVEN_RING];
    unsigned given_n;
} speaker_t;

#define SAY_EMPH        1u
#define SAY_STRONG      2u       /* a function word keeps its strong form */
#define SAY_SPELL       4u
#define SAY_NO_BREAK    8u
#define SAY_AFTER_R     16u      /* a linking r already carries this word's start */
#define NOT_WORD_START  0x100u   /* internal to say_word: a linking r took the word-start flag */

static const char wh_words[] = "what\0where\0when\0why\0who\0which\0how\0";
/* a long phrase may be broken before one of these */
static const char break_words[] = "and\0but\0or\0because\0which\0while\0when\0if\0so\0although\0though\0unless\0until\0whereas\0";
/* words that tell what kind of word follows (data/homographs.txt) */
static const char cue_verb[] = "to\0will\0would\0can\0could\0shall\0should\0may\0might\0must\0did\0do\0does\0don't\0didn't\0i\0you\0we\0they\0not\0please\0";
static const char cue_noun[] = "a\0an\0the\0this\0that\0my\0your\0his\0her\0its\0our\0their\0of\0in\0on\0no\0some\0any\0each\0every\0";
static const char cue_past[] = "have\0has\0had\0was\0were\0been\0be\0is\0are\0i've\0you've\0we've\0they've\0";
static const char months[] = "january\0february\0march\0april\0may\0june\0july\0august\0september\0october\0november\0december\0";

static void end_phrase(speaker_t *sp, unsigned tone);

static void push(speaker_t *sp, unsigned ph, unsigned stress, unsigned flags)
{
    unsigned fr = holly_push_phone(sp->t, (uint8_t)ph, (uint8_t)stress, (uint8_t)flags, sp->cb, sp->user);
    if (fr) {
        /* the buffer was full and was split at this word's start */
        sp->frames += fr;
        sp->last_start = 0;
    }
}

static void say_word(speaker_t *sp, const char *word, unsigned len, unsigned how)
{
    uint8_t ph[MAX_WPH], st[MAX_WPH];
    unsigned n, i, flags0 = 0, h16;
    int func = 0, weak, emphasis = (how & SAY_EMPH) != 0;
    char cue = 0;

    if (len > MAX_WORD)
        len = MAX_WORD;
    if (!(how & SAY_NO_BREAK) && sp->t->nphones >= BREAK_MIN_PHONES && list_find(break_words, word, len) >= 0)
        end_phrase(sp, TONE_MINOR);
    if (sp->last_len && sp->phrase_words > 0) {
        if (list_find(cue_verb, sp->last_word, sp->last_len) >= 0) cue = '1';
        else if (list_find(cue_noun, sp->last_word, sp->last_len) >= 0) cue = '2';
        else if (list_find(cue_past, sp->last_word, sp->last_len) >= 0) cue = '3';
    }
    weak = !emphasis && !(how & SAY_STRONG);
    n = word_to_phones(word, len, ph, st, MAX_WPH, &func, ((how & SAY_SPELL) ? W_SPELL : 0u) | (weak ? W_WEAK : 0u), cue);
    if (n == 0)
        return;
    weak = weak && func;
    /* "the" and "to" keep a close vowel before a vowel sound: "the end",
     * "to eat"; the word before is still in the buffer */
    if (sp->last_close && sp->t->nphones > 0 && is_vowel_ph(ph[0]))
        sp->t->phones[sp->t->nphones - 1].ph = (uint8_t)sp->last_close;
    if (sp->phrase_words == 0 && list_find(wh_words, word, len) >= 0)
        sp->wh_question = 1;
    if (func && !emphasis)
        flags0 |= PF_FUNC;
    /* a content word said again soon is old information: no accent */
    h16 = word_hash(word, len, 0) & 0xFFFFu;
    if (!func && !emphasis) {
        for (i = 0; i < GIVEN_RING; i++)
            if (sp->given[i] == h16)
                flags0 |= PF_GIVEN;
        sp->given[sp->given_n++ % GIVEN_RING] = (uint16_t)h16;
    }

    /* linking r: a word spelt with a final r, ending in a vowel, before a vowel */
    if (sp->last_link_r && sp->phrase_words > 0 && sp->t->nphones > 0 && is_vowel_ph(ph[0])) {
        push(sp, PH_R, 0, flags0 | PF_WSTART);
        flags0 |= NOT_WORD_START;
    }
    if (how & SAY_AFTER_R)
        flags0 |= NOT_WORD_START;
    sp->last_start = sp->t->nphones;   /* after the r: a strong-form retake keeps it */
    for (i = 0; i < n; i++) {
        unsigned flags = flags0 & 0xFFu;
        /* stress digits -> planner levels: 1 primary -> 2, 2 secondary -> 1 */
        unsigned s = (st[i] == 1) ? 2u : (st[i] == 2) ? 1u : 0u;
        if (emphasis && s == 2)
            flags |= PF_EMPH;
        if (i == 0 && !(flags0 & NOT_WORD_START))
            flags |= PF_WSTART;
        if (i + 1 == n)
            flags |= PF_WEND;
        push(sp, ph[i], s, flags);
    }
    for (i = 0; i < len; i++)
        sp->last_word[i] = word[i];
    sp->last_len = len;
    sp->last_weak = weak;
    sp->last_link_r = is_vowel_ph(ph[n - 1]) && len >= 2
                      && (word[len - 1] == 'r' || (word[len - 1] == 'e' && word[len - 2] == 'r'));
    sp->last_month = 0;
    sp->last_close = 0;
    if (weak && len == 3 && word[0] == 't' && word[1] == 'h' && word[2] == 'e')
        sp->last_close = PH_IY;
    else if (weak && len == 2 && word[0] == 't' && word[1] == 'o')
        sp->last_close = PH_UH;
    sp->phrase_words++;
}

static void say_cstr(speaker_t *sp, const char *w)
{
    say_word(sp, w, str_len(w), SAY_NO_BREAK);
}

static void end_phrase(speaker_t *sp, unsigned tone)
{
    if (tone == TONE_QUESTION && sp->wh_question)
        tone = TONE_STATEMENT;      /* wh-questions fall like statements */
    /* a phrase-final function word gets its strong form ("what is it FOR?") */
    if (tone != TONE_MINOR && sp->last_weak && sp->last_start < sp->t->nphones) {
        char w[MAX_WORD];
        unsigned i, l = sp->last_len;
        for (i = 0; i < l; i++)
            w[i] = sp->last_word[i];
        sp->t->nphones = sp->last_start;
        sp->last_link_r = 0;        /* a linking r was said before last_start and stays */
        sp->phrase_words--;
        /* last_weak is set only by say_word(), with the word's length beside
         * it, and no word is empty: the checker's l == 0 path does not exist */
        // cppcheck-suppress uninitvar
        say_word(sp, w, l, SAY_NO_BREAK | SAY_STRONG | (sp->t->nphones && sp->t->phones[sp->t->nphones - 1].ph == PH_R
                                                         && (sp->t->phones[sp->t->nphones - 1].flags & PF_WSTART) ? SAY_AFTER_R : 0u));
    }
    sp->frames += holly_flush_phrase(sp->t, tone, sp->cb, sp->user);
    sp->last_weak = 0;
    sp->last_start = 0;
    sp->last_close = 0;
    if (tone != TONE_MINOR) {
        sp->phrase_words = 0;
        sp->wh_question = 0;
        sp->last_len = 0;
        sp->last_link_r = 0;
    }
}

/* ---- numbers ------------------------------------------------------------ */

static const char ones[] = "zero\0one\0two\0three\0four\0five\0six\0seven\0eight\0nine\0ten\0eleven\0twelve\0"
                           "thirteen\0fourteen\0fifteen\0sixteen\0seventeen\0eighteen\0nineteen\0";
/* indexed by the tens digit; 0 and 1 are never used */
static const char tens[] = "-\0-\0twenty\0thirty\0forty\0fifty\0sixty\0seventy\0eighty\0ninety\0";
/* cardinal, ordinal pairs for the irregular ordinals; the rest add "th" */
static const char ordinals[] = "one\0first\0two\0second\0three\0third\0five\0fifth\0eight\0eighth\0nine\0ninth\0twelve\0twelfth\0";

#define MAX_NUM_WORDS 20   /* "nine hundred and ninety nine" x3 plus "million", "thousand" */

typedef struct {
    const char *w[MAX_NUM_WORDS];
    unsigned n;
} numwords_t;

static void nw_add(numwords_t *nw, const char *w)
{
    if (nw->n < MAX_NUM_WORDS)
        nw->w[nw->n++] = w;
}

/* British reading: "and" before the tens and units when anything precedes
 * them ("one hundred and five", "two thousand and nine"). */
static void nw_below_1000(numwords_t *nw, unsigned v, int and_before)
{
    if (v >= 100) {
        nw_add(nw, list_get(ones, v / 100));
        nw_add(nw, "hundred");
        v %= 100;
        and_before = 1;
    }
    if (v == 0)
        return;
    if (and_before)
        nw_add(nw, "and");
    if (v >= 20) {
        nw_add(nw, list_get(tens, v / 10));
        v %= 10;
        if (v == 0)
            return;
    }
    nw_add(nw, list_get(ones, v));
}

static void nw_cardinal(numwords_t *nw, unsigned v)
{
    int said = 0;
    if (v == 0) {
        nw_add(nw, "zero");
        return;
    }
    if (v >= 1000000u) {
        nw_below_1000(nw, v / 1000000u, 0);
        nw_add(nw, "million");
        v %= 1000000u;
        said = 1;
    }
    if (v >= 1000u) {
        nw_below_1000(nw, v / 1000u, 0);
        nw_add(nw, "thousand");
        v %= 1000u;
        said = 1;
    }
    nw_below_1000(nw, v, said);
}

#define ORDINAL_BUF 16   /* longest: "seventeenth" (11) */

static void say_cardinal(speaker_t *sp, unsigned v, int ordinal)
{
    numwords_t nw;
    unsigned i;
    nw.n = 0;
    nw_cardinal(&nw, v);
    for (i = 0; i < nw.n; i++) {
        const char *w = nw.w[i];
        if (ordinal && i + 1 == nw.n) {
            char buf[ORDINAL_BUF];
            unsigned l = str_len(w), k;
            int irr = list_find(ordinals, w, l);
            if (irr >= 0 && !(irr & 1)) {
                say_cstr(sp, list_get(ordinals, (unsigned)irr + 1u));
                return;
            }
            for (k = 0; k < l && k < ORDINAL_BUF - 4; k++)
                buf[k] = w[k];
            if (buf[k - 1] == 'y') {           /* twenty -> twentieth */
                buf[k - 1] = 'i';
                buf[k++] = 'e';
            }
            buf[k++] = 't';
            buf[k++] = 'h';
            say_word(sp, buf, k, SAY_NO_BREAK);
            return;
        }
        say_cstr(sp, w);
    }
}

static void say_digits(speaker_t *sp, const char *d, unsigned len)
{
    unsigned i;
    for (i = 0; i < len; i++)
        say_cstr(sp, d[i] == '0' ? "oh" : list_get(ones, (unsigned)(d[i] - '0')));
}

static void say_two_digits(speaker_t *sp, unsigned v)
{
    if (v < 10)
        say_cstr(sp, "oh");
    say_cardinal(sp, v, 0);
}

/* Four-digit years: 1100-1999 in pairs ("nineteen eighty two"), 2000-2009
 * as a cardinal ("two thousand and five"), 2010-2099 in pairs again. */
static int say_year(speaker_t *sp, unsigned v)
{
    if ((v >= 1100 && v <= 1999) || (v >= 2010 && v <= 2099)) {
        say_cardinal(sp, v / 100, 0);
        if (v % 100 == 0)
            say_cstr(sp, "hundred");
        else
            say_two_digits(sp, v % 100);
        return 1;
    }
    return 0;
}

#define MAX_DIGITS 9    /* longest run read as one cardinal: below a thousand million */
#define DIGIT_BUF  16   /* digits kept for digit-by-digit reading of longer runs */

/* The byte k places after s, or 0 from the end of the text on.  The text is
 * `length` bytes and need not be terminated, so every read of it, and above
 * all every look ahead, comes through here; a NUL inside it ends it early. */
static char at(const char *s, const char *end, unsigned k)
{
    return (size_t)(end - s) > k ? s[k] : 0;
}

/* Reads a digit run (with thousands commas) at *ps.  Returns the digit
 * count; digits holds the first DIGIT_BUF of them and *value the number
 * when it has at most MAX_DIGITS digits. */
static unsigned scan_number(const char **ps, const char *end, char *digits, unsigned *value, int *grouped)
{
    const char *s = *ps;
    unsigned n = 0, v = 0;
    *grouped = 0;
    while (is_digit(at(s, end, 0)) || (at(s, end, 0) == ',' && n > 0 && is_digit(at(s, end, 1)) && is_digit(at(s, end, 2)) && is_digit(at(s, end, 3)) && !is_digit(at(s, end, 4)))) {
        if (at(s, end, 0) == ',') {
            *grouped = 1;
        } else {
            if (n < DIGIT_BUF)
                digits[n] = at(s, end, 0);
            n++;
            if (n <= MAX_DIGITS)
                v = v * 10u + (unsigned)(at(s, end, 0) - '0');
        }
        s++;
    }
    *ps = s;
    *value = v;
    return n;
}

/* Is the text at s a space and then a month name with a capital initial? */
static int month_follows(const char *s, const char *end)
{
    char w[10];
    unsigned l = 0;
    if (at(s, end, 0) != ' ')
        return 0;
    while (at(s, end, 0) == ' ')
        s++;
    if (!is_upper(at(s, end, 0)))
        return 0;
    while ((is_letter(at(s, end, 0)) || is_upper(at(s, end, 0))) && l < sizeof w)
        w[l++] = lower(at(s++, end, 0));
    return list_find(months, w, l) >= 0;
}

/* The pound sign in UTF-8 (U+00A3) is the two bytes C2 A3. */
#define POUND_BYTE1 0xC2u
#define POUND_BYTE2 0xA3u

/* "£5", "£5.50", "£0.50", "$1": s is at the first digit. */
static const char *say_money(speaker_t *sp, const char *s, const char *end, int dollars)
{
    char digits[DIGIT_BUF];
    unsigned v, n, minor = 0;
    int grouped;
    n = scan_number(&s, end, digits, &v, &grouped);
    if (at(s, end, 0) == '.' && is_digit(at(s, end, 1)) && is_digit(at(s, end, 2)) && !is_digit(at(s, end, 3))) {
        minor = (unsigned)(at(s, end, 1) - '0') * 10u + (unsigned)(at(s, end, 2) - '0');
        s += 3;
    }
    if (n > MAX_DIGITS)
        say_digits(sp, digits, n < DIGIT_BUF ? n : DIGIT_BUF);
    else if (v || !minor)
        say_cardinal(sp, v, 0);
    if (v || !minor || n > MAX_DIGITS)
        say_cstr(sp, dollars ? (v == 1 ? "dollar" : "dollars") : (v == 1 ? "pound" : "pounds"));
    if (minor) {
        say_cardinal(sp, minor, 0);
        if (!v)
            say_cstr(sp, dollars ? "cents" : "pence");
    }
    return s;
}

#define MAX_HOUR 23u
#define MAX_DAY  31u

/* A number starting at s (a digit).  Returns the position after it. */
static const char *say_number(speaker_t *sp, const char *s, const char *end)
{
    char digits[DIGIT_BUF];
    unsigned v, n;
    int grouped, was_month = sp->last_month;
    n = scan_number(&s, end, digits, &v, &grouped);
    if (n > MAX_DIGITS) {
        say_digits(sp, digits, n < DIGIT_BUF ? n : DIGIT_BUF);
        return s;
    }
    /* time of day: 9:30, 14:05, 7:00 */
    if (n <= 2 && v <= MAX_HOUR && at(s, end, 0) == ':' && is_digit(at(s, end, 1)) && is_digit(at(s, end, 2)) && !is_digit(at(s, end, 3))) {
        unsigned mm = (unsigned)(at(s, end, 1) - '0') * 10u + (unsigned)(at(s, end, 2) - '0');
        say_cardinal(sp, v, 0);
        if (mm == 0)
            say_cstr(sp, "o'clock");
        else
            say_two_digits(sp, mm);
        return s + 3;
    }
    /* ordinals: 1st, 22nd, 3rd, 4th */
    if (((at(s, end, 0) == 's' && at(s, end, 1) == 't') || (at(s, end, 0) == 'n' && at(s, end, 1) == 'd') || (at(s, end, 0) == 'r' && at(s, end, 1) == 'd')
         || (at(s, end, 0) == 't' && at(s, end, 1) == 'h')) && !is_letter(at(s, end, 2)) && !is_upper(at(s, end, 2))) {
        say_cardinal(sp, v, 1);
        return s + 2;
    }
    /* dates: "5 November" -> the fifth of November; "November 5" -> November the fifth */
    if (n <= 2 && v >= 1 && v <= MAX_DAY && at(s, end, 0) != '.' && at(s, end, 0) != '%') {
        if (month_follows(s, end)) {
            say_cstr(sp, "the");
            say_cardinal(sp, v, 1);
            say_cstr(sp, "of");
            return s;
        }
        if (was_month) {
            say_cstr(sp, "the");
            say_cardinal(sp, v, 1);
            return s;
        }
    }
    if (!(n == 4 && !grouped && say_year(sp, v)))
        say_cardinal(sp, v, 0);
    if (at(s, end, 0) == '.' && is_digit(at(s, end, 1))) {
        s++;
        say_cstr(sp, "point");
        while (is_digit(at(s, end, 0))) {
            say_cstr(sp, list_get(ones, (unsigned)(at(s, end, 0) - '0')));
            s++;
        }
    }
    if (at(s, end, 0) == '%') {
        say_cstr(sp, "per");
        say_cstr(sp, "cent");
        s++;
    } else if (at(s, end, 0) == 'p' && !is_letter(at(s, end, 1)) && !is_upper(at(s, end, 1))) {
        say_cstr(sp, "pence");
        s++;
    }
    return s;
}

/* ---- abbreviations ------------------------------------------------------ */

/* abbreviation, expansion pairs; a full stop after one is not a sentence end */
static const char abbreviations[] = "mr\0mister\0mrs\0missis\0ms\0ms\0dr\0doctor\0prof\0professor\0"
                                    "vs\0versus\0etc\0etcetera\0ltd\0limited\0";
/* only with a capital initial ("St" is handled separately: saint or street) */
static const char cap_abbreviations[] = "rd\0road\0ave\0avenue\0";

/* ---- the text ----------------------------------------------------------- */

#define INITIALISM_MAX 3u   /* "BBC", "UK": longer all-capitals words are read as words */

unsigned text_speak(holly_t *t, const char *text, size_t length, holly_pcm_cb cb, void *user)
{
    speaker_t sp;
    const char *s = text, *end = text + length;
    char word[MAX_WORD + 1];
    unsigned wlen = 0, i;
    int caps = 1, cap1 = 0;

    {
        unsigned char *z = (unsigned char *)&sp;
        for (i = 0; i < sizeof sp; i++)
            z[i] = 0;
    }
    sp.t = t;
    sp.cb = cb;
    sp.user = user;
    t->nphones = 0;
    for (s = text; at(s, end, 0); s++)
        if (is_letter(*s))
            sp.emphasis_allowed = 1;
    s = text;

    for (;;) {
        unsigned char c = (unsigned char)at(s, end, 0);
        if (is_letter((char)c) || is_upper((char)c)
            || (c == '\'' && wlen > 0 && (is_letter(at(s, end, 1)) || is_upper(at(s, end, 1))))) {
            if (wlen == 0)
                cap1 = is_upper((char)c);
            if (is_upper((char)c))
                c = (unsigned char)lower((char)c);
            else if (c != '\'')
                caps = 0;
            if (wlen < MAX_WORD)
                word[wlen++] = (char)c;
            s++;
            continue;
        }
        if (wlen) {
            unsigned how = 0;
            int ab;
            if (wlen == 2 && cap1 && word[0] == 's' && word[1] == 't') {
                /* "St Albans" is a saint, "Baker St" a street */
                const char *a = s;
                if (at(a, end, 0) == '.')
                    a++;
                while (at(a, end, 0) == ' ')
                    a++;
                say_cstr(&sp, is_upper(at(a, end, 0)) ? "saint" : "street");
                if (at(s, end, 0) == '.' && at(a, end, 0))
                    s++;
            } else if ((ab = list_find(abbreviations, word, wlen)) >= 0 && !(ab & 1)) {
                say_cstr(&sp, list_get(abbreviations, (unsigned)ab + 1u));
                if (at(s, end, 0) == '.')
                    s++;
            } else if (cap1 && (ab = list_find(cap_abbreviations, word, wlen)) >= 0 && !(ab & 1)) {
                say_cstr(&sp, list_get(cap_abbreviations, (unsigned)ab + 1u));
                if (at(s, end, 0) == '.')
                    s++;
            } else if (wlen == 2 && cap1 && word[0] == 'n' && word[1] == 'o' && at(s, end, 0) == '.'
                       && (is_digit(at(s, end, 1)) || (at(s, end, 1) == ' ' && is_digit(at(s, end, 2))))) {
                say_cstr(&sp, "number");
                s++;
            } else if (caps && sp.emphasis_allowed && wlen >= 2 && wlen <= INITIALISM_MAX
                       && !find_exception(word, wlen, 0)) {
                /* a short all-capitals word that is not a common word is an
                 * initialism: "BBC", "UK", "TV" */
                say_word(&sp, word, wlen, how | SAY_SPELL);
            } else {
                if (caps && wlen > 1 && sp.emphasis_allowed)
                    how |= SAY_EMPH;
                say_word(&sp, word, wlen, how);
                if (cap1 && list_find(months, word, wlen) >= 0)
                    sp.last_month = 1;
            }
            wlen = 0;
            caps = 1;
            continue;                /* look at the same character again */
        }
        if (c == 0)
            break;
        caps = 1;
        if (is_digit((char)c)) {
            s = say_number(&sp, s, end);
            continue;
        }
        if ((c == POUND_BYTE1 && (unsigned char)at(s, end, 1) == POUND_BYTE2 && is_digit(at(s, end, 2))) || (c == '$' && is_digit(at(s, end, 1)))) {
            s = say_money(&sp, s + (c == '$' ? 1 : 2), end, c == '$');
            continue;
        }
        if (c == '.' || c == '!' || c == '?' || c == ';' || c == ':') {
            unsigned tone = c == '?' ? TONE_QUESTION : c == '!' ? TONE_EXCLAIM
                          : (c == ';' || c == ':') ? TONE_CONTINUE : TONE_STATEMENT;
            /* a run of punctuation ("...", "?!") is one phrase end */
            while (at(s, end, 0) == '.' || at(s, end, 0) == '!' || at(s, end, 0) == '?' || at(s, end, 0) == ';' || at(s, end, 0) == ':') {
                if (at(s, end, 0) == '?') tone = TONE_QUESTION;
                else if (at(s, end, 0) == '!' && tone != TONE_QUESTION) tone = TONE_EXCLAIM;
                s++;
            }
            end_phrase(&sp, tone);
            continue;
        }
        if (c == ',' || c == '(' || c == ')' || (c == '-' && at(s, end, 1) == '-') || (c == '\n' && at(s, end, 1) == '\n'))
            end_phrase(&sp, TONE_CONTINUE);
        else if (c == '&')
            say_cstr(&sp, "and");
        else if (c == '+')
            say_cstr(&sp, "plus");
        else if (c == '=')
            say_cstr(&sp, "equals");
        else if (c == '@')
            say_cstr(&sp, "at");
        else if (c == '%') {
            say_cstr(&sp, "per");
            say_cstr(&sp, "cent");
        }
        s++;   /* anything else (space, symbols, other bytes) separates words */
    }
    end_phrase(&sp, TONE_STATEMENT);
    return sp.frames;
}
