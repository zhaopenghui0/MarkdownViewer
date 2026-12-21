/*
 * Raw-island protection for constructs the WYSIWYG editor cannot round-trip.
 *
 * The editor (Toast UI) drops or rewrites several Markdown constructs when it
 * serializes a document: front matter, HTML blocks and tags, reference links,
 * footnotes, math, hard line breaks, "<T>" in prose, and so on.  Saving that
 * output would silently change the user's file.
 *
 * protect() runs before the text is handed to the editor and replaces each such
 * construct with something the editor does preserve verbatim:
 *   - block constructs  -> a fenced code block whose language is "raw-<kind>"
 *   - inline constructs -> an inline code span starting with an invisible mark
 *   - hard line breaks  -> a small inline code span showing a return arrow
 * restore() runs on the editor's output and turns every island back into the
 * original source text, so untouched constructs are saved exactly as read.
 * Islands stay editable: the user sees (and can change) the raw source.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.MoyueProtect = factory();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';

  const MARK = '\u2063';            // invisible separator: every inline island starts with it, so nothing extra is shown
  const ZERO = '\u200b', ONE = '\u200c';
  const BREAK_SPAN = /`\u2063\u2062([\u200b\u200c]{16})\u2063[^`\n]*`/g;
  const RAW_SPAN = /`\u2063\u2063([^`\n]*)`/g;
  const FENCE_ESCAPE = '`\u2063`\u2063`';   // stands for a literal ``` inside a block island
  const BREAK_LABEL = '\u21b5';      // ↵

  const BLOCK_TAGS = new Set(('address article aside base basefont blockquote body caption center col colgroup ' +
    'dd details dialog dir div dl dt fieldset figcaption figure footer form frame frameset h1 h2 h3 h4 h5 h6 ' +
    'head header hr html iframe legend li link main menu menuitem nav noframes ol optgroup option p param ' +
    'section source summary table tbody td tfoot th thead title tr track ul video audio script style pre textarea').split(' '));
  const RAW_END_TAGS = new Set(['script', 'style', 'pre', 'textarea']);

  function encodeIndex(n) {
    let out = '';
    for (let bit = 15; bit >= 0; bit--) out += ((n >> bit) & 1) ? ONE : ZERO;
    return out;
  }
  function decodeIndex(bits) {
    let n = 0;
    for (const ch of bits) n = (n << 1) | (ch === ONE ? 1 : 0);
    return n;
  }
  function normalizeId(id) { return id.trim().replace(/\s+/g, ' ').toLowerCase(); }

  // Lines that belong to fenced code (never touched), plus where each block starts and ends.
  function markCode(lines) {
    const code = new Array(lines.length).fill(false);
    const blocks = new Map();
    let open = null;
    for (let i = 0; i < lines.length; i++) {
      const m = /^[ \t>]*(`{3,}|~{3,})(.*)$/.exec(lines[i]);
      if (open) {
        code[i] = true;
        if (m && m[1][0] === open.ch && m[1].length >= open.len && m[2].trim() === '') { blocks.set(open.start, i); open = null; }
        continue;
      }
      if (m && !(m[1][0] === '`' && m[2].includes('`'))) { open = { ch: m[1][0], len: m[1].length, start: i }; code[i] = true; }
    }
    if (open) blocks.set(open.start, lines.length - 1);
    code.blocks = blocks;
    return code;
  }

  const TABLE_SEPARATOR = /^\s*\|?\s*:?-+:?\s*(\|\s*:?-+:?\s*)*\|?\s*$/;
  function markTables(lines, code) {
    const table = new Array(lines.length).fill(false);
    for (let i = 1; i < lines.length; i++) {
      if (code[i] || code[i - 1] || !lines[i].includes('-') || !lines[i].includes('|')) continue;
      if (!TABLE_SEPARATOR.test(lines[i]) || !lines[i - 1].includes('|')) continue;
      table[i - 1] = table[i] = true;
      for (let j = i + 1; j < lines.length && lines[j].trim() !== '' && lines[j].includes('|') && !code[j]; j++) table[j] = true;
    }
    return table;
  }

  // Splits a line into alternating text / inline-code segments.
  function splitCodeSpans(line) {
    const parts = [];
    let textStart = 0, pos = 0;
    while (pos < line.length) {
      if (line[pos] !== '`') { pos++; continue; }
      let n = 1;
      while (line[pos + n] === '`') n++;
      let search = pos + n, close = -1;
      while (search < line.length) {
        const at = line.indexOf('`', search);
        if (at < 0) break;
        let m = 1;
        while (line[at + m] === '`') m++;
        if (m === n) { close = at; break; }
        search = at + m;
      }
      if (close < 0) { pos += n; continue; }
      if (pos > textStart) parts.push({ text: line.slice(textStart, pos), code: false });
      parts.push({ text: line.slice(pos, close + n), code: true });
      pos = textStart = close + n;
    }
    if (textStart < line.length) parts.push({ text: line.slice(textStart), code: false });
    return parts;
  }

  function protect(markdown) {
    const state = { breaks: [], islands: 0 };
    const source = String(markdown == null ? '' : markdown).replace(/\r\n/g, '\n');
    state.trailingNewline = /[^\n]\n$/.test(source);   // the editor never writes the final newline
    const lines = source.split('\n');
    const code = markCode(lines);
    const inTable = markTables(lines, code);

    // Reference and footnote definitions are needed up front to recognise their uses.
    const refIds = new Set(), noteIds = new Set();
    for (let i = 0; i < lines.length; i++) {
      if (code[i]) continue;
      let m = /^ {0,3}\[\^([^\]\n]+)\]:/.exec(lines[i]);
      if (m) { noteIds.add(normalizeId(m[1])); continue; }
      m = /^ {0,3}\[([^\]\n]+)\]:\s*\S/.exec(lines[i]);
      if (m) refIds.add(normalizeId(m[1]));
    }

    const out = [];
    const blockIsland = (kind, body) => {
      // A literal ``` inside an island would end its fence early: hide it behind an invisible mark.
      body = body.map(line => line.replace(/```/g, FENCE_ESCAPE));
      if (out.length && out[out.length - 1].trim() !== '') out.push('');
      out.push('```raw-' + kind, ...body, '```', '');
      state.islands++;
      return true;
    };

    // ---- inline protection ---------------------------------------------------
    const isAutolink = tag => /^<[A-Za-z][A-Za-z0-9+.-]*:[^\s>]*>$/.test(tag) || /^<[^\s@<>]+@[^\s@<>]+>$/.test(tag);
    function inlineMatches(text, table) {
      const hits = [];
      const add = (re, accept) => {
        re.lastIndex = 0;
        let m;
        while ((m = re.exec(text))) {
          const raw = m[0];
          if (!raw || raw.includes('`') || (table && raw.includes('|'))) continue;
          if (accept && !accept(raw, m)) continue;
          hits.push({ start: m.index, end: m.index + raw.length, raw });
        }
      };
      add(/<!--.*?-->/g);
      add(/<\/?[A-Za-z][A-Za-z0-9-]*(?:\s[^<>\n]*)?\/?>/g, (raw, m) => !isAutolink(raw) && text[m.index - 1] !== '(' &&
        !(table && /^<br\s*\/?>$/i.test(raw)));
      if (!table) {
        add(/\$\$[^$\n]+\$\$/g);
        add(/(?<![\\$\w])\$(?![\s$])([^$\n]+?)(?<![\s\\])\$(?![\w$])/g, raw => /[A-Za-z\\^_{}=+*/<>-]/.test(raw.slice(1, -1)));
      }
      add(/\[\^[^\]\n]+\]/g, raw => noteIds.has(normalizeId(raw.slice(2, -1))));
      // Image title, subscript ~x~ : the editor drops or escapes these.
      add(/!\[[^\]\n]*\]\([^)\s]+\s+(?:"[^"\n]*"|'[^'\n]*')\)/g);
      if (!table) add(/(?<![~\\])~(?![~\s])[^~\n]*?(?<![\s\\])~(?!~)/g);
      // Emphasis around CJK punctuation ("**注意：**这是"): not emphasis under CommonMark's
      // flanking rules, so the editor would show and re-save it as escaped asterisks.
      add(/(\*\*|__)(?=\S)[^\n]*?(?<=\S)\1|(?<![*\\])\*(?![*\s])[^*\n]*?(?<![*\s\\])\*(?!\*)/g, (raw, m) => {
        const mark = raw.startsWith('**') || raw.startsWith('__') ? 2 : 1;
        const before = text[m.index - 1], first = raw[mark], last = raw[raw.length - mark - 1], after = text[m.index + raw.length];
        const punct = ch => ch !== undefined && /[\p{P}\p{S}]/u.test(ch);
        const space = ch => ch === undefined || /\s/.test(ch);
        const wordish = ch => ch !== undefined && !space(ch) && !punct(ch);
        return (punct(first) && wordish(before)) || (punct(last) && wordish(after));
      });
      add(/!?\[([^\]\n]*)\]\[([^\]\n]*)\]/g, (raw, m) => refIds.has(normalizeId(m[2] || m[1])));
      add(/https?:\/\/[^\s<>()[\]'"\u3000-\u303f\uff00-\uffef]+/g, (raw, m) => {
        const before = text[m.index - 1];
        if (before === '(' || before === '<' || before === '"' || before === '=' || before === '[') return false;
        return /[_*~\\]/.test(raw);
      });
      hits.sort((a, b) => a.start - b.start || b.end - a.end);
      const kept = [];
      for (const hit of hits) {
        const last = kept[kept.length - 1];
        if (last && hit.start < last.end) continue;          // overlaps an earlier hit
        kept.push(hit);
      }
      // Adjacent islands must become one span: two spans side by side would
      // read as a single longer backtick run.
      const merged = [];
      for (const hit of kept) {
        const last = merged[merged.length - 1];
        if (last && last.end === hit.start) { last.end = hit.end; last.raw += hit.raw; }
        else merged.push({ ...hit });
      }
      return merged;
    }
    function protectText(text, table, afterCode, beforeCode) {
      // An island touching a real code span would merge with it into one longer run.
      const hits = inlineMatches(text, table).filter(hit => !(hit.start === 0 && afterCode) && !(hit.end === text.length && beforeCode));
      if (!hits.length) return text;
      let result = '', cursor = 0;
      for (const hit of hits) {
        result += text.slice(cursor, hit.start) + '`' + MARK + MARK + hit.raw + '`';
        cursor = hit.end;
        state.islands++;
      }
      return result + text.slice(cursor);
    }
    function protectInline(line, table) {
      if (!/[<$\[h~*_]/.test(line)) return line;
      const parts = splitCodeSpans(line);
      return parts.map((part, index) => part.code ? part.text :
        protectText(part.text, table, index > 0 && parts[index - 1].code, index + 1 < parts.length && parts[index + 1].code)).join('');
    }

    const hardBreakEnd = line => {
      if (/ {2,}$/.test(line) && line.trim() !== '') return { text: line.replace(/ +$/, ''), kind: 'spaces', raw: line.match(/ +$/)[0] };
      if (/(^|[^\\])\\$/.test(line) && line.trim() !== '') return { text: line.slice(0, -1), kind: 'backslash', raw: '\\' };
      return null;
    };
    const blockStart = /^\s*(#{1,6}(\s|$)|[-*+]\s|\d+[.)]\s|>|```|~~~|\||\[\^|\$\$|---+\s*$|===+\s*$)/;

    // ---- front matter --------------------------------------------------------
    let i = 0;
    if (lines[0] === '---' && lines.length > 2 && /^[^\s:#][^:\n]*:(\s|$)/.test(lines[1])) {
      for (let j = 2; j < Math.min(lines.length, 400); j++) {
        if (lines[j] === '---' || lines[j] === '...') {
          if (blockIsland('yaml', lines.slice(1, j))) i = j + 1;
          break;
        }
      }
    }

    // ---- main pass -----------------------------------------------------------
    while (i < lines.length) {
      const line = lines[i];
      if (code[i]) {
        // A fenced block that itself contains fences (markdown shown inside markdown)
        // is written back with a broken outer fence by the editor: keep it verbatim.
        const end = code.blocks.get(i);
        if (end !== undefined && /^ {0,3}(`{3,}|~{3,})/.test(line) &&
            lines.slice(i + 1, end).some(l => /^[ \t]*(`{3,}|~{3,})/.test(l)) &&
            blockIsland('code', lines.slice(i, end + 1))) { i = end + 1; continue; }
        out.push(line); i++; continue;
      }

      // Multi-line HTML comments are preserved by the editor; keep their contents out of our scans.
      if (/^\s*<!--/.test(line) && !line.includes('-->')) {
        let j = i;
        while (j < lines.length && !lines[j].includes('-->')) j++;
        for (let k = i; k <= Math.min(j, lines.length - 1); k++) out.push(lines[k]);
        i = j + 1; continue;
      }

      // $$ math block
      if (/^ {0,3}\$\$/.test(line)) {
        if (/^ {0,3}\$\$.+\$\$\s*$/.test(line) && line.trim().length > 4) {
          if (blockIsland('math', [line])) { i++; continue; }
        } else {
          let j = i + 1;
          while (j < lines.length && j < i + 500 && !/\$\$\s*$/.test(lines[j])) j++;
          if (j < lines.length && /\$\$\s*$/.test(lines[j]) && blockIsland('math', lines.slice(i, j + 1))) { i = j + 1; continue; }
        }
      }

      // footnote definition (with indented continuation lines)
      if (/^ {0,3}\[\^[^\]\n]+\]:/.test(line)) {
        let j = i + 1;
        while (j < lines.length && (/^( {4}|\t)/.test(lines[j]) || (lines[j].trim() === '' && j + 1 < lines.length && /^( {4}|\t)/.test(lines[j + 1])))) j++;
        if (blockIsland('note', lines.slice(i, j))) { i = j; continue; }
      }

      // reference link definitions
      if (/^ {0,3}\[(?!\^)[^\]\n]+\]:\s*\S/.test(line)) {
        let j = i + 1;
        while (j < lines.length && /^ {0,3}\[(?!\^)[^\]\n]+\]:\s*\S/.test(lines[j])) j++;
        if (blockIsland('ref', lines.slice(i, j))) { i = j; continue; }
      }

      // HTML block (type 1, 6 or 7 of CommonMark), only at the left margin
      const tag = /^ {0,3}<(\/?)([A-Za-z][A-Za-z0-9-]*)(?:\s[^<>]*)?(\/?)>/.exec(line);
      if (tag && !inTable[i]) {
        const name = tag[2].toLowerCase();
        const wholeLine = /^ {0,3}<\/?[A-Za-z][A-Za-z0-9-]*(?:\s[^<>]*)?\/?>\s*$/.test(line);
        if (BLOCK_TAGS.has(name) || wholeLine) {
          let j = i;
          if (RAW_END_TAGS.has(name) && !tag[1]) {
            const closing = new RegExp('</' + name + '>', 'i');
            while (j < lines.length - 1 && !closing.test(lines[j])) j++;
            j++;
          } else {
            while (j < lines.length && lines[j].trim() !== '' && !code[j]) j++;
          }
          if (blockIsland('html', lines.slice(i, j))) { i = j; continue; }
        }
      }

      // ordinary line: inline islands and hard breaks
      const table = inTable[i];
      const heading = /^ {0,3}#{1,6}(\s|$)/.test(line);
      let text;
      let breakInfo = (!table && !heading) ? hardBreakEnd(line) : null;
      text = protectInline(breakInfo ? breakInfo.text : line, table);
      while (breakInfo && i + 1 < lines.length && !code[i + 1] && lines[i + 1].trim() !== '' &&
             !blockStart.test(lines[i + 1]) && !inTable[i + 1]) {
        const next = lines[i + 1];
        const indent = /^[ \t]*/.exec(next)[0];
        state.breaks.push({ raw: breakInfo.raw + '\n' + indent });
        text += '`' + MARK + '\u2062' + encodeIndex(state.breaks.length - 1) + MARK + BREAK_LABEL + '`';
        state.islands++;
        i++;
        const rest = next.slice(indent.length);
        breakInfo = hardBreakEnd(rest);
        text += protectInline(breakInfo ? breakInfo.text : rest, false);
      }
      out.push(text);
      i++;
    }

    state.text = state.islands ? out.join('\n') : source;
    return state;
  }

  // Turns the editor's output back into the user's original constructs.
  function restore(markdown, state) {
    let text = fixBreaks(String(markdown == null ? '' : markdown));
    const finish = result => (state && state.trailingNewline && result && !result.endsWith('\n')) ? result + '\n' : result;
    if (!state || !state.islands) return finish(text);
    // block islands (line based so nested fences and blank lines are exact)
    const lines = text.split('\n'), out = [];
    for (let i = 0; i < lines.length; i++) {
      const open = /^```raw-([a-z]+)\s*$/.exec(lines[i]);
      if (!open) { out.push(lines[i]); continue; }
      let j = i + 1;
      while (j < lines.length && lines[j].trim() !== '```') j++;
      const body = lines.slice(i + 1, j);
      if (open[1] === 'yaml') out.push('---', ...body, '---');
      else out.push(...body);
      i = j;
    }
    text = out.join('\n');
    text = text.split(FENCE_ESCAPE).join('```');
    text = text.replace(BREAK_SPAN, (m, bits) => {
      const item = state.breaks[decodeIndex(bits)];
      return item ? item.raw : '\n';
    });
    text = text.replace(RAW_SPAN, (m, raw) => raw);
    return finish(text);
  }

  // The editor writes a literal "<br>" line for the empty paragraph between two
  // paragraphs of one list item; in the source that was just a blank line.
  // It also drops the backslash of an escaped pipe inside a code span in a table
  // cell, which would split the cell when the file is read again.
  function fixBreaks(text) {
    text = text.replace(/^[ \t]*<br>[ \t]*$/gm, '');
    if (!text.includes('`') || !text.includes('|')) return text;
    const lines = text.split('\n');
    const code = markCode(lines);
    return lines.map((line, i) => {
      if (code[i] || !/^\s*\|.*\|\s*$/.test(line) || !line.includes('`')) return line;
      return splitCodeSpans(line).map(part => part.code ? part.text.replace(/(?<!\\)\|/g, '\\|') : part.text).join('');
    }).join('\n');
  }

  return { protect, restore, MARK, version: 1 };
});
