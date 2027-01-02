// Offline Chinese Pinyin Initials + Fuzzy Subsequence Search Engine (0 dependencies)
// Uses browser/ICU zh-CN Pinyin collation + common music polyphone overrides.

(function (global) {
  'use strict';

  const zhCollator = new Intl.Collator('zh-CN');

  // Exact ICU zh-CN Pinyin initial boundary characters (23 initials, excluding i/u/v)
  const INITIAL_LETTERS = 'abcdefghjklmnopqrstwxyz';
  const BOUNDARY_CHARS = [
    '阿', '八', '嚓', '哒', '妸', '发', '旮', '哈',
    '丌', '咔', '垃', '妈', '拿', '噢', '趴', '七',
    '然', '仨', '他', '哇', '夕', '丫', '匝',
  ];

  // Common polyphones in song titles so both readings match (e.g. 音乐 -> yy / yl)
  const POLYPHONES = {
    '乐': ['y', 'l'],
    '重': ['c', 'z'],
    '长': ['c', 'z'],
    '行': ['x', 'h'],
    '还': ['h', 'h'],
    '都': ['d', 'd'],
    '调': ['d', 't'],
    '传': ['c', 'z'],
    '弹': ['t', 'd'],
    '觉': ['j', 'j'],
    '了': ['l', 'l'],
    '着': ['z', 'z'],
    '降': ['j', 'x'],
    '藏': ['c', 'z'],
    '解': ['j', 'x'],
    '单': ['d', 's'],
    '朝': ['c', 'z'],
    '系': ['x', 'j'],
    '宿': ['s', 'x'],
    '颤': ['c', 'z'],
    '刹': ['c', 's'],
    '给': ['g', 'j'],
    '盛': ['s', 'c'],
    '乘': ['c', 's'],
    '参': ['c', 's'],
    '省': ['s', 'x'],
    '强': ['q', 'j'],
    '率': ['l', 's'],
    '校': ['x', 'j'],
    '奇': ['q', 'j'],
    '仇': ['c', 'q'],
    '区': ['q', 'o'],
    '查': ['c', 'z'],
    '曾': ['z', 'c'],
    '贾': ['j', 'g'],
    '柏': ['b', 'p'],
    '薄': ['b', 'p'],
    '秘': ['m', 'b'],
    '便': ['b', 'p'],
    '泊': ['b', 'p'],
    '差': ['c', 'c'],
    '称': ['c', 'c'],
    '臭': ['c', 'x'],
    '畜': ['c', 'x'],
    '大': ['d', 'd'],
    '度': ['d', 'd'],
    '恶': ['e', 'w'],
    '否': ['f', 'p'],
    '干': ['g', 'g'],
    '和': ['h', 'h'],
    '会': ['h', 'k'],
    '划': ['h', 'h'],
    '几': ['j', 'j'],
    '夹': ['j', 'g'],
    '间': ['j', 'j'],
    '将': ['j', 'j'],
    '教': ['j', 'j'],
    '结': ['j', 'j'],
    '劲': ['j', 'j'],
    '卡': ['k', 'q'],
    '壳': ['k', 'q'],
    '落': ['l', 'l'],
    '露': ['l', 'l'],
    '绿': ['l', 'l'],
    '埋': ['m', 'm'],
    '没': ['m', 'm'],
    '秘': ['m', 'b'],
    '模': ['m', 'm'],
    '难': ['n', 'n'],
    '胖': ['p', 'p'],
    '炮': ['p', 'b'],
    '瀑': ['p', 'b'],
    '栖': ['q', 'x'],
    '切': ['q', 'q'],
    '亲': ['q', 'q'],
    '曲': ['q', 'q'],
    '圈': ['q', 'j'],
    '塞': ['s', 's'],
    '散': ['s', 's'],
    '色': ['s', 's'],
    '折': ['z', 's'],
    '什': ['s', 's'],
    '识': ['s', 'z'],
    '数': ['s', 's'],
    '说': ['s', 's'],
    '似': ['s', 's'],
    '弹': ['t', 'd'],
    '提': ['t', 'd'],
    '吐': ['t', 't'],
    '为': ['w', 'w'],
    '鲜': ['x', 'x'],
    '相': ['x', 'x'],
    '血': ['x', 'x'],
    '咽': ['y', 'y'],
    '殷': ['y', 'y'],
    '员': ['y', 'y'],
    '载': ['z', 'z'],
    '脏': ['z', 'z'],
    '爪': ['z', 'z'],
    '转': ['z', 'z'],
  };

  function isHan(ch) {
    const code = ch.charCodeAt(0);
    return code >= 0x4e00 && code <= 0x9fff;
  }

  function getCharInitials(ch) {
    if (POLYPHONES[ch]) {
      // Deduplicate in case both readings share same initial
      const set = [];
      for (const l of POLYPHONES[ch]) {
        if (!set.includes(l)) set.push(l);
      }
      return set;
    }
    if (!isHan(ch)) {
      const lower = ch.toLowerCase();
      return /[a-z0-9]/.test(lower) ? [lower] : [];
    }
    // Binary search on BOUNDARY_CHARS using ICU zh-CN collation
    let lo = 0;
    let hi = BOUNDARY_CHARS.length - 1;
    let idx = 0;
    while (lo <= hi) {
      const mid = (lo + hi) >> 1;
      if (zhCollator.compare(ch, BOUNDARY_CHARS[mid]) >= 0) {
        idx = mid;
        lo = mid + 1;
      } else {
        hi = mid - 1;
      }
    }
    return [INITIAL_LETTERS[idx]];
  }

  // Build compact searchable metadata for a track title
  // Returns { rawLower, primaryInitials, charInitialOptions }
  function buildSearchIndex(text) {
    const raw = String(text || '');
    const rawLower = raw.toLowerCase();
    const charInitialOptions = [];
    let primaryInitials = '';

    for (const ch of raw) {
      const opts = getCharInitials(ch);
      if (opts.length > 0) {
        charInitialOptions.push(opts);
        primaryInitials += opts[0];
      }
    }
    return { rawLower, primaryInitials, charInitialOptions };
  }

  // Check if query matches contiguous Pinyin initials (handling polyphones)
  function matchInitialsContiguous(charOpts, q) {
    const n = charOpts.length;
    const m = q.length;
    if (m === 0 || m > n) return -1;
    for (let start = 0; start <= n - m; start++) {
      let ok = true;
      for (let j = 0; j < m; j++) {
        if (!charOpts[start + j].includes(q[j])) {
          ok = false;
          break;
        }
      }
      if (ok) return start;
    }
    return -1;
  }

  // Fuzzy subsequence match on a string or array of char option arrays
  // Returns a score (>0 if matched, higher = tighter/earlier), or 0 if no match
  function fuzzySubseqScore(haystack, q, isOptionArray) {
    const m = q.length;
    if (m === 0) return 0;
    let qi = 0;
    let firstPos = -1;
    let lastPos = -1;
    let consecutive = 0;
    let prevPos = -2;

    for (let i = 0; i < haystack.length && qi < m; i++) {
      const hit = isOptionArray
        ? haystack[i].includes(q[qi])
        : haystack[i] === q[qi];
      if (hit) {
        if (firstPos < 0) firstPos = i;
        if (i === prevPos + 1) consecutive++;
        prevPos = i;
        lastPos = i;
        qi++;
      }
    }
    if (qi < m) return 0;

    const span = lastPos - firstPos + 1;
    const compactness = m / Math.max(span, 1);
    const earlyBonus = Math.max(0, 1 - firstPos * 0.04);
    return Math.round(35 + compactness * 30 + consecutive * 6 + earlyBonus * 10);
  }

  // Score a track against a user query. Returns 0 for no match, higher = better match.
  function scoreTrack(indexObj, query) {
    const q = String(query || '').trim().toLowerCase();
    if (!q) return 1;

    // 1. Exact substring match in title (highest priority)
    const rawPos = indexObj.rawLower.indexOf(q);
    if (rawPos >= 0) {
      return 200 - Math.min(rawPos, 50) + (rawPos === 0 ? 40 : 0);
    }

    // 2. Contiguous Pinyin initial match (e.g. "gbqq" -> "告白气球")
    const cleanQ = q.replace(/\s+/g, '');
    if (/^[a-z0-9]+$/.test(cleanQ)) {
      const pyPos = matchInitialsContiguous(indexObj.charInitialOptions, cleanQ);
      if (pyPos >= 0) {
        return 160 - Math.min(pyPos, 40) + (pyPos === 0 ? 30 : 0);
      }
    }

    // 3. Fuzzy subsequence on raw characters (e.g. "周伦" -> "周杰伦", "告白球" -> "告白气球")
    const rawFuzzy = fuzzySubseqScore(indexObj.rawLower, cleanQ, false);
    if (rawFuzzy > 0) {
      return rawFuzzy + 20;
    }

    // 4. Fuzzy subsequence on Pinyin initials (e.g. "gbq" -> "告白气球")
    if (/^[a-z0-9]+$/.test(cleanQ)) {
      const pyFuzzy = fuzzySubseqScore(indexObj.charInitialOptions, cleanQ, true);
      if (pyFuzzy > 0) {
        return pyFuzzy;
      }
    }

    return 0;
  }

  const api = { buildSearchIndex, scoreTrack, getCharInitials };
  if (typeof module !== 'undefined' && module.exports) {
    module.exports = api;
  } else {
    global.EspunePinyin = api;
  }
})(typeof window !== 'undefined' ? window : globalThis);
