// Root Word - Wellspring: the Greek or Hebrew behind an English word.
// A port of firmware/src/wellspring.cpp; builds the word study as a list of
// paragraphs that the word sheet draws.
import 'pack.dart';

enum WsStyle { title, big, label, accent, body, muted, rule }

class WsPara {
  final String text;
  final WsStyle style;
  final double gap; // space above
  final bool center;
  const WsPara(this.text, this.style, [this.gap = 0, this.center = false]);
}

String _join(List<String?> parts) => parts.where((p) => p != null && p.isNotEmpty).join(' ');

// ---------------------------------------------------------------- Greek grammar

String? _greekCase(String c) =>
    const {'N': 'nominative', 'G': 'genitive', 'D': 'dative', 'A': 'accusative', 'V': 'vocative'}[c];
String? _number(String c) => c == 'S' ? 'singular' : c == 'P' ? 'plural' : null;
String? _greekGender(String c) => const {'M': 'masculine', 'F': 'feminine', 'N': 'neuter'}[c];
String? _person(String c) => const {'1': '1st person', '2': '2nd person', '3': '3rd person'}[c];

String _at(String s, int i) => i < s.length ? s[i] : '';

String _caseNumGender(String s) => _join([_greekCase(_at(s, 0)), _number(_at(s, 1)), _greekGender(_at(s, 2))]);

String? _greekExtra(String s) => const {
      'C': 'comparative', 'S': 'superlative', 'T': 'title', 'L': 'name of a place', 'P': 'name of a person',
      'LG': 'name of a people', 'PG': 'name of a people', 'N': 'negative', 'I': 'interrogative',
    }[s];

String _greekVerb(List<String> p) {
  if (p.length < 2) return 'verb';
  final tvm = p[1];
  var i = 0;
  var second = false;
  if (_at(tvm, i) == '2') {
    second = true;
    i++;
  }
  final tense = {
    'P': 'present', 'I': 'imperfect', 'F': second ? 'second future' : 'future',
    'A': second ? 'second aorist' : 'aorist', 'R': second ? 'second perfect' : 'perfect',
    'L': second ? 'second pluperfect' : 'pluperfect',
  }[_at(tvm, i++)];
  final voice = const {
    'A': 'active', 'M': 'middle', 'P': 'passive', 'E': 'middle or passive', 'D': 'middle (deponent)',
    'O': 'passive (deponent)', 'N': 'middle or passive (deponent)', 'Q': 'impersonal active',
  }[_at(tvm, i++)];
  final m = _at(tvm, i);
  final mood = const {
    'I': 'indicative', 'S': 'subjunctive', 'O': 'optative', 'M': 'imperative', 'N': 'infinitive',
    'P': 'participle', 'R': 'imperative participle',
  }[m];
  if (tense == null && voice == null && mood == null) return 'verb';
  var out = 'verb, ${_join([tense, voice, mood])}';
  if (p.length >= 3) {
    final q = p[2];
    if (m == 'P' || m == 'R') {
      out += ', ${_caseNumGender(q)}';
    } else if (q.length >= 2) {
      out += ', ${_join([_person(q[0]), _number(q[1])])}';
    }
  }
  return out;
}

String? _greekPronoun(String c) => const {
      'P': 'personal pronoun', 'R': 'relative pronoun', 'D': 'demonstrative pronoun', 'I': 'interrogative pronoun',
      'X': 'indefinite pronoun', 'K': 'correlative pronoun', 'Q': 'correlative or interrogative pronoun',
      'C': 'reciprocal pronoun', 'F': 'reflexive pronoun', 'S': 'possessive pronoun',
    }[c];

String greekGrammar(String codeIn) {
  final sp = codeIn.indexOf(' ');
  final code = sp < 0 ? codeIn : codeIn.substring(0, sp);
  final p = code.split('-');
  if (p.isEmpty || p[0].isEmpty) return '';
  final k = p[0];
  switch (k) {
    case 'V':
      return _greekVerb(p);
    case 'ADV':
      return 'adverb';
    case 'CONJ':
      return 'conjunction';
    case 'COND':
      return 'conditional (if)';
    case 'PREP':
      return 'preposition';
    case 'INJ':
      return 'interjection';
    case 'PRT':
      return p.length > 1 && p[1] == 'N' ? 'particle (not)' : p.length > 1 && p[1] == 'I' ? 'particle (question)' : 'particle';
    case 'HEB':
      return 'Hebrew word';
    case 'ARAM':
      return 'Aramaic word';
  }
  String out;
  if (k == 'N') {
    out = 'noun';
  } else if (k == 'A') {
    out = 'adjective';
  } else if (k == 'T') {
    out = 'article (the)';
  } else if (k.length == 1 && _greekPronoun(k) != null) {
    out = _greekPronoun(k)!;
  } else {
    return '';
  }
  if (p.length >= 2) {
    var f = p[1];
    final detail = <String?>[];
    if (f.isNotEmpty && '123'.contains(f[0])) {
      detail.add(_person(f[0]));
      f = f.substring(1);
      if (k == 'S' && f.isNotEmpty) {
        if (_number(f[0]) != null) detail.add('(of ${f[0] == 'S' ? 'one' : 'many'})');
        f = f.substring(1);
      }
    }
    if (f == 'PRI') {
      detail.add('proper name, not declined');
    } else if (f == 'NUI') {
      detail.add('number, not declined');
    } else if (f == 'LI' || f == 'OI') {
      detail.add('not declined');
    } else {
      detail.add(_caseNumGender(f));
    }
    final d = _join(detail);
    if (d.isNotEmpty) out += ', $d';
  }
  if (p.length >= 3) {
    final x = _greekExtra(p[2]);
    if (x != null) out += ' ($x)';
  }
  return out;
}

// ---------------------------------------------------------------- Hebrew grammar

String? _hebGender(String c) => const {'m': 'masculine', 'f': 'feminine', 'b': 'common', 'c': 'common'}[c];
String? _hebNumber(String c) => const {'s': 'singular', 'p': 'plural', 'd': 'dual'}[c];
String? _hebState(String c) => const {'a': 'absolute', 'c': 'construct', 'd': 'determined'}[c];

String? _hebStem(String c, bool aramaic) {
  switch (c) {
    case 'q':
      return aramaic ? 'Peal' : 'Qal';
    case 'p':
      return aramaic ? 'Pael' : 'Piel';
    case 'h':
      return aramaic ? 'Haphel' : 'Hiphil';
    case 't':
      return aramaic ? 'Hithpeel' : 'Hithpael';
  }
  return const {
    'N': 'Niphal', 'P': 'Pual', 'H': 'Hophal', 'o': 'Polel', 'O': 'Polal', 'r': 'Hithpolel', 'm': 'Poel',
    'M': 'Poal', 'k': 'Palel', 'K': 'Pulal', 'Q': 'Qal passive', 'l': 'Pilpel', 'L': 'Polpal', 'f': 'Hithpalpel',
    'D': 'Nithpael', 'j': 'Pealal', 'i': 'Pilel', 'u': 'Hothpaal', 'c': 'Tiphil', 'v': 'Hishtaphel',
    'w': 'Nithpalel', 'y': 'Nithpoel', 'z': 'Hithpoel', 'a': 'Aphel', 'e': 'Hithpaal',
  }[c];
}

String? _hebConjugation(String c) => const {
      'p': 'perfect', 'q': 'perfect with waw (sequential)', 'i': 'imperfect', 'w': 'imperfect with waw (sequential)',
      'h': 'cohortative', 'j': 'jussive', 'v': 'imperative', 'r': 'participle', 's': 'passive participle',
      'a': 'infinitive absolute', 'c': 'infinitive construct', 'u': 'imperfect with waw',
    }[c];

String _hebPGN(String s, int i) {
  final out = <String?>[];
  if (i < s.length && '123'.contains(s[i])) out.add(_person(s[i++]));
  if (i < s.length) out.add(_hebGender(s[i++]));
  if (i < s.length) out.add(_hebNumber(s[i++]));
  if (i < s.length) out.add(_hebState(s[i++]));
  return _join(out);
}

String _hebSegment(String s, bool aramaic) {
  if (s.isEmpty) return '';
  final k = s[0], t = _at(s, 1);
  String withPgn(String out, int at) {
    final pgn = _hebPGN(s, at);
    return pgn.isEmpty ? out : '$out, $pgn';
  }

  switch (k) {
    case 'V':
      {
        final conj = _at(s, 2);
        final out = 'verb, ${_join([_hebStem(t, aramaic), _hebConjugation(conj)])}';
        if (conj == 'a' || conj == 'c') return out;
        return withPgn(out, 3);
      }
    case 'N':
      if (t == 'p') {
        final String u = _at(s, 2);
        return u == 'l' ? 'name of a place' : u == 't' ? 'name (title)' : 'personal name';
      }
      return withPgn(t == 'g' ? 'noun (people or nation)' : t == 't' ? 'noun (title)' : 'noun', 2);
    case 'A':
      return withPgn(
          t == 'c' ? 'number' : t == 'o' ? 'ordinal number' : t == 'g' ? 'adjective (people or nation)' : 'adjective', 2);
    case 'P':
      return withPgn(
          const {
                'p': 'personal pronoun', 'd': 'demonstrative pronoun', 'i': 'interrogative pronoun',
                'f': 'indefinite pronoun', 'r': 'relative pronoun',
              }[t] ??
              'pronoun',
          2);
    case 'S':
      if (t == 'd') return 'suffix: toward';
      if (t == 'h') return 'suffix: extra he';
      if (t == 'n') return 'suffix: extra nun';
      {
        final pgn = _hebPGN(s, 2);
        return pgn.isEmpty ? 'suffix' : 'suffix ($pgn)';
      }
    case 'R':
      return t == 'd' ? 'preposition + the' : 'preposition';
    case 'C':
      return 'and';
    case 'c':
      return 'and (sequential)';
    case 'D':
      return 'adverb';
    case 'T':
      return const {
            'd': 'the', 'o': 'object marker', 'n': 'negative', 'i': 'question marker', 'j': 'interjection',
            'm': 'demonstrative', 'r': 'relative (who, which)', 'a': 'affirmation', 'e': 'exhortation',
            'c': 'conjunction',
          }[t] ??
          'particle';
  }
  return '';
}

String hebrewGrammar(String code) {
  if (code.length < 2) return '';
  final aramaic = code[0] == 'A';
  final parts = code.substring(1).split('/').map((s) => _hebSegment(s, aramaic)).where((d) => d.isNotEmpty);
  final out = parts.join(' + ');
  return out.isNotEmpty && aramaic ? 'Aramaic: $out' : out;
}

// ---------------------------------------------------------------- the word study

final _points = RegExp('[ְ-ׇ]');

String _clean(String s) {
  final out = s.replaceAll('<', '').replaceAll('>', '');
  return out == 'obj.' ? '(marks the object of the verb)' : out;
}

String _bare(String s) {
  const tails = [',', '.', ';', ':', ';', '·', '׃'];
  var again = true;
  while (again && s.isNotEmpty) {
    again = false;
    for (final t in tails) {
      if (s.length > t.length && s.endsWith(t)) {
        s = s.substring(0, s.length - t.length);
        again = true;
      }
    }
  }
  return s;
}

/// The English word as shown in the title: no quotes or punctuation around it.
String bareEnglish(String w) => w.replaceAll(RegExp(r'''[,.;:!?)'"]+$'''), '').replaceAll(RegExp(r'''^[('"]+'''), '');

Future<List<WsPara>> buildWordStudy(Pack pack, int verse, String english, String tag, {bool points = true}) async {
  final doc = <WsPara>[];
  String shaped(String s) => points ? s : s.replaceAll(_points, '');
  final f = tag.split(';');
  final flags = f.isNotEmpty ? f[0] : '', strongs = f.length > 1 ? f[1] : '', links = f.length > 2 ? f[2] : '';
  doc.add(WsPara('“${bareEnglish(english)}”', WsStyle.title, 0, true));

  final orig = <List<String>>[];
  final origText = await pack.extra('orig');
  if (origText != null) {
    for (final item in origText.line(verse).split('\t')) {
      final p = item.split('|');
      if (p.length >= 5) orig.add(p);
    }
  }
  final linked = <List<String>>[];
  for (final l in links.split(',')) {
    final k = int.tryParse(l) ?? 0;
    if (k >= 1 && k <= orig.length) linked.add(orig[k - 1]);
  }
  final shown = <String>{};
  Future<bool> dictionary(String strong) async {
    if (strong.length < 2) return false;
    final lang = strong[0];
    final n = int.tryParse(RegExp(r'^\d+').stringMatch(strong.substring(1)) ?? '') ?? 0;
    if (n <= 0 || (lang != 'G' && lang != 'H')) return false;
    if (!shown.add(strong)) return false;
    final lex = await pack.extra(lang == 'G' ? 'lex_greek' : 'lex_hebrew');
    final entry = lex?.line(n) ?? '';
    if (entry.isEmpty) return false;
    final e = entry.split('|');
    String field(int i) => i < e.length ? e[i] : '';
    doc.add(WsPara("Strong's $lang$n", WsStyle.label, 28));
    var head = field(0);
    if (field(1).isNotEmpty) head += '  ${field(1)}';
    if (field(2).isNotEmpty) head += '  (${field(2)})';
    doc.add(WsPara(shaped(head), WsStyle.accent, 6));
    if (field(3).isNotEmpty) doc.add(WsPara(shaped(field(3)), WsStyle.body, 10));
    if (field(4).isNotEmpty) doc.add(WsPara(shaped('In the KJV: ${field(4)}'), WsStyle.body, 10));
    if (field(5).isNotEmpty) doc.add(WsPara(shaped('Origin: ${field(5)}'), WsStyle.muted, 10));
    return true;
  }

  var first = true;
  for (final o in linked) {
    if (!first) doc.add(const WsPara('', WsStyle.rule, 28));
    first = false;
    final hebrew = o[2].startsWith('H');
    doc.add(WsPara(shaped(_bare(o[0])), WsStyle.big, 24, true));
    var say = o[1];
    if (o[2].isNotEmpty) say += '   ·   ${o[2]}';
    doc.add(WsPara(shaped(say), WsStyle.muted, 4, true));
    if (o[4].isNotEmpty) doc.add(WsPara('Here it means: ${shaped(_clean(o[4]))}', WsStyle.body, 20));
    var g = hebrew ? hebrewGrammar(o[3]) : greekGrammar(o[3]);
    if (g.isNotEmpty) {
      g = g[0].toUpperCase() + g.substring(1);
      doc.add(WsPara('$g.', WsStyle.body, 10));
    }
    await dictionary(o[2]);
  }
  if (linked.isEmpty) {
    var any = false;
    for (final s in strongs.split(',')) {
      if (s.isNotEmpty && await dictionary(s)) any = true;
    }
    if (!any) {
      doc.add(WsPara(
          flags.contains('i')
              ? 'This word is in italics in the KJV. The translators added it so the English reads well; '
                  'there is no Greek or Hebrew word behind it.'
              : 'There is no Greek or Hebrew word linked to this English word.',
          WsStyle.muted,
          24));
    }
  }
  return doc;
}
